// The necklace's layer (SYSTEM.md §10.3): inside or over the shirt, and the checks that say it is where it should be.
//
// `jewellery.necklace.layer` (the catalogue's field, registered by the recipe architect): "over:<layer>" (the chain rests
// on that garment layer's outer shell) or "under:<layer>" (skin -> chain -> layer: it lies on what is below the layer,
// entering at the collar edge, hidden under it). <layer> is a wardrobe layer, inner to outer ("top", "outer"). Given, or
// seeded from the outfit (only states the outfit allows), the design and the style cluster; the same grammar as
// hair.tuck without regions. A choker (or any chain whose front stays above the neckline) is on the skin: under the
// innermost layer.
//
// Checks (diagnoseNecklace): necklace.air-span (the back arc hanging in air instead of resting on the nape, the
// trapezius or the collar), necklace.layer-violation (the chain on the wrong side of a layer) and necklace.through-cloth
// (a link through a garment's face rather than in at its edge). Pure functions of the chain's curve and the layers'
// fields; the caller (the figure's driver) passes its shells.
import type { NecklaceSpec, NeckLandmarks, V3 } from "./necklace.ts";
import { publishedStream } from "../species.ts";

export type NecklaceLayer = `over:${string}` | `under:${string}`;
const LAYER = /^(over|under):([a-z][a-z0-9-]{0,31})$/;
/** Parse the recipe field: "over:<layer>" | "under:<layer>" (throws on anything else; "seeded" is the caller's). */
export function parseNecklaceLayer(value: string): { side: "over" | "under"; layer: string } {
  const m = LAYER.exec(value);
  if (!m) throw new Error(`jewellery.necklace.layer: "${value}" is not "over:<layer>" or "under:<layer>"`);
  return { side: m[1] as "over" | "under", layer: m[2]! };
}

/** The design classes the layer's odds read (from the spec alone; first match wins). */
export type NecklaceDesign = "statement" | "locket" | "tag" | "pendant" | "fine-chain";
export function necklaceDesign(s: NecklaceSpec): NecklaceDesign {
  const k = s.pendant.kind;
  if ((k !== "none" && s.pendant.size >= 0.02) || s.gauge >= 0.0024) return "statement";
  if (k === "locket") return "locket";
  if ((k === "bar" || k === "initial") && s.gauge >= 0.0016) return "tag";
  if (k !== "none") return "pendant";
  return s.gauge <= 0.0011 ? "fine-chain" : "pendant";
}
/** P(over | design): the recipe architect's soft priors (unverified). */
export const OVER_ODDS: Readonly<Record<NecklaceDesign, number>> = { statement: 0.85, pendant: 0.7, locket: 0.5, "fine-chain": 0.35, tag: 0.3 };
/** The style cluster's tilt on the odds of over (unverified). */
export const CLUSTER_OVER_TILT: Readonly<Record<string, number>> = { none: 1, minimal: 0.8, traditional: 1, "alt-punk": 1.25, maximalist: 1.4 };
/** Loops this short are chokers: always on the skin (the recipe architect's CHOKER_MAX_LENGTH). */
export const CHOKER_MAX_LENGTH = 0.38;

/**
 * One garment layer at the neck, inner to outer. neckline: the wardrobe's NecklineRecipe.kind (wardrobe.top.neckline);
 * open: the front open (wardrobe.outer.closure = open); depth: the neckline's depth below the notch at the front (m),
 * measured by the caller from the garment's own neckline loop on the live neck (never a catalogue number).
 * collar: "stand": a collar standing up round the back of the neck (her jacket's): an open front still has a back for
 * the chain to rest on, so over that layer is legal: on the collar's outer face at the back, falling into the open front
 * onto what lies below (never mid-back on the garment: the chain is under the collar or over it).
 */
export interface NeckGarment {
  readonly name: string;
  readonly neckline: "crew" | "v-neck" | "scoop" | "none";
  readonly open?: boolean;
  readonly collar?: "stand" | "none";
  readonly depth: number;
}
export interface LayerOption { readonly layer: NecklaceLayer; readonly valid: boolean; readonly why: string; readonly weight: number }
/**
 * The layer states this outfit allows for this necklace, each with why and a weight (the seed's odds among the valid).
 * drop: how far below the notch the chain's front hangs (m; the caller's sim, or ~ the loop's slack when unknown).
 * legal: the outfit's legal states, from the catalogue's one gate legalNecklaceLayers(outfit)
 * (@keel-engine/entity/character-catalogue, packs/necklace-layer.ts), which resolve checks too: states outside it are
 * invalid here, so the seed and resolve never drift apart. Garment names are the wardrobe layers (top, outer).
 */
export interface NecklaceLayerOpts { readonly cluster?: string; readonly drop?: number; readonly legal?: readonly string[]; readonly explicit?: boolean }
export function necklaceLayerOptions(spec: NecklaceSpec, garments: readonly NeckGarment[], o: NecklaceLayerOpts = {}): LayerOption[] {
  if (!garments.length) return [];
  const design = necklaceDesign(spec);
  const tilt = CLUSTER_OVER_TILT[o.cluster ?? "traditional"] ?? 1;
  const p0 = OVER_ODDS[design], odds = (p0 / (1 - p0)) * tilt, pOver = odds / (1 + odds);
  const drop = o.drop ?? Math.max(0, (spec.length - 0.37) * 0.45);
  const choker = spec.length <= CHOKER_MAX_LENGTH;
  const out: LayerOption[] = [];
  const outerClosed = (g: NeckGarment) => !g.open;
  const standOpen = (g: NeckGarment) => !!g.open && g.collar === "stand";
  // (the owner's call: over an open stand collar only for a statement chain a recipe picks explicitly; a seed never draws it)
  const standWhy = (g: NeckGarment) => design !== "statement" ? `over ${g.name}'s stand collar is for a statement chain only (this is ${design}): the chain is hidden under the collar`
    : !o.explicit ? `over ${g.name}'s stand collar only when a recipe picks it explicitly (never seeded)` : "";
  garments.forEach((g, i) => {
    // over: resting on this layer needs it under the chain all round: a closed front whose neckline the chain's front
    // hangs below (or the chain lies on skin in the opening, which is under, not over)
    const overWhy = choker ? `a choker (${spec.length} m <= ${CHOKER_MAX_LENGTH}) is on the skin`
      : standOpen(g) ? standWhy(g)
      : !outerClosed(g) ? `${g.name} is open: the chain shows on the skin`
      : drop <= g.depth ? `the front (${(drop * 1000).toFixed(0)} mm) stays above ${g.name}'s neckline (${(g.depth * 1000).toFixed(0)} mm)` : "";
    out.push({ layer: `over:${g.name}`, valid: !overWhy, why: overWhy || (standOpen(g) ? `on ${g.name}'s stand collar at the back, into its open front (${design})` : `rests on ${g.name}'s shell (${design})`), weight: overWhy ? 0 : pOver * (i === garments.length - 1 ? 1 : 0.5) });
    // under: on what lies below; under the innermost it is the skin (a choker's only state)
    const uWhy = choker && i !== 0 ? `a choker lies on the skin: under ${garments[0]!.name}` : "";
    out.push({ layer: `under:${g.name}`, valid: !uWhy, why: uWhy || (i === 0 ? `on the skin under ${g.name}, in at its collar` : `over ${garments[i - 1]!.name}, under ${g.name}`), weight: uWhy ? 0 : (choker ? 1 : (1 - pOver)) * (i === 0 ? 1 : 0.5) });
  });
  if (!o.legal) return out;
  const legal = new Set(o.legal);
  return out.map((x) => (!x.valid || legal.has(x.layer) ? x : { layer: x.layer, valid: false, why: `not a state this outfit allows (legalNecklaceLayers: ${o.legal!.join(", ")})`, weight: 0 }));
}
/**
 * The fixed default (the recipe architect's defaultNecklaceLayer(outfit), the owner's call): a stand collar or a closed
 * neck (a crew top, a zipped or half-closed jacket) puts the chain under:<innermost>, on the skin, hidden behind the
 * shirt at the back; not a draw. null where the outfit leaves it to the seed. A recipe's pick or an override still wins.
 */
export function defaultNecklaceLayer(garments: readonly NeckGarment[]): NecklaceLayer | null {
  if (!garments.length) return null;
  const closedNeck = garments.some((g) => g.collar === "stand" || (g.name !== garments[0]!.name ? !g.open : g.neckline === "crew"));
  return closedNeck ? `under:${garments[0]!.name}` as NecklaceLayer : null;
}
/** A seeded layer among the valid options (deterministic in seed), or null when the outfit has no layer at the neck.
 *  The fixed default (defaultNecklaceLayer) comes first: the seed draws only where the outfit leaves the layer open. */
export function seedNecklaceLayer(seed: unknown, spec: NecklaceSpec, garments: readonly NeckGarment[], o: NecklaceLayerOpts = {}): NecklaceLayer | null {
  const fixed = defaultNecklaceLayer(garments);
  if (fixed) return fixed;
  const opts = necklaceLayerOptions(spec, garments, o).filter((x) => x.valid && x.weight > 0);
  if (!opts.length) return null;
  const tot = opts.reduce((s, x) => s + x.weight, 0);
  let u = publishedStream(seed, "jewellery.necklace.layer").f() * tot;
  for (const x of opts) { u -= x.weight; if (u < 0) return x.layer; }
  return opts[opts.length - 1]!.layer;
}

// ---------------------------------------------------------------- checks

type F3 = (x: number, y: number, z: number) => number;
export interface LayerField { readonly name: string; readonly d: F3 }
export interface NecklaceFinding {
  readonly code: "necklace.air-span" | "necklace.layer-violation" | "necklace.through-cloth";
  readonly severity: "red" | "amber";
  readonly message: string;
  readonly value: number;
  readonly at?: number;
}
const grad = (f: F3, p: V3): V3 => {
  const h = 2e-4, g = [f(p[0] + h, p[1], p[2]) - f(p[0] - h, p[1], p[2]), f(p[0], p[1] + h, p[2]) - f(p[0], p[1] - h, p[2]), f(p[0], p[1], p[2] + h) - f(p[0], p[1], p[2] - h)];
  const l = Math.hypot(g[0]!, g[1]!, g[2]!) || 1;
  return [g[0]! / l, g[1]! / l, g[2]! / l];
};
/** The loop nodes behind the neck (the back arc): behind the plane through the neck's centre, across the notch-C7 axis. */
export function backArc(curve: readonly V3[], neck: NeckLandmarks): number[] {
  const mid: V3 = [(neck.notch[0] + neck.c7[0]) / 2, (neck.notch[1] + neck.c7[1]) / 2, (neck.notch[2] + neck.c7[2]) / 2];
  const fx = neck.notch[0] - neck.c7[0], fz = neck.notch[2] - neck.c7[2], fl = Math.hypot(fx, fz) || 1;
  const out: number[] = [];
  curve.forEach((p, i) => { if (((p[0] - mid[0]) * fx + (p[2] - mid[2]) * fz) / fl < 0) out.push(i); });
  return out;
}
/**
 * The back arc against its support (the surface it rests on: nape, trapezius, collar): the share of its nodes within
 * tol of it, and its longest run of nodes off it (m along the chain).
 */
export function backArcSupport(curve: readonly V3[], neck: NeckLandmarks, support: F3, radius: number, tol = 0.0015): { n: number; onFrac: number; maxSpan: number; worst: number; spanAt: number } {
  const idx = backArc(curve, neck), n = curve.length;
  if (!idx.length) return { n: 0, onFrac: 1, maxSpan: 0, worst: 0, spanAt: -1 };
  const back = new Set(idx);
  const gap = (i: number) => { const p = curve[i]!; return support(p[0], p[1], p[2]) - radius; };
  let on = 0, worst = 0;
  for (const i of idx) { const g = gap(i); if (g <= tol) on++; worst = Math.max(worst, g); }
  // free spans: the chain between two supported nodes with only off-support back nodes between (m along the chain)
  const isOff = (i: number) => back.has(i) && gap(i) > tol;
  const seg = (i: number) => { const a = curve[(i - 1 + n) % n]!, b = curve[i]!; return Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]); };
  let maxSpan = 0, spanAt = -1, s0 = 0;
  while (s0 < n && isOff(s0)) s0++;
  if (s0 === n) { for (let i = 0; i < n; i++) maxSpan += seg(i); spanAt = 0; }
  else {
    let run = -1, start = -1;
    for (let st = 1; st <= n; st++) {
      const i = (s0 + st) % n;
      if (isOff(i)) { if (run < 0) { run = 0; start = i; } run += seg(i); }
      else if (run >= 0) { run += seg(i); if (run > maxSpan) { maxSpan = run; spanAt = start; } run = -1; }
    }
  }
  return { n: idx.length, onFrac: on / idx.length, maxSpan, worst, spanAt };
}
/**
 * The chain's layer findings. layers: the garment layers at the neck, inner to outer, as solids (d < 0 inside the
 * garment, the body included). skin: the skin's field. The layer state says which the chain rests on and which lie over
 * it: over:L -> outside L and every layer under it; under:L -> outside the layers under L, and never on L's face.
 * Through-cloth: a node within its radius of an overlying layer's face where that face runs along the skin (the
 * garment's face, not its cut edge: an under chain goes in at the collar edge).
 */
export function diagnoseNecklace(o: {
  readonly curve: readonly V3[]; readonly radius: number; readonly neck: NeckLandmarks; readonly layer: NecklaceLayer;
  readonly layers: readonly LayerField[]; readonly skin: F3; readonly support: F3; readonly tol?: number; readonly maxSpan?: number; readonly onFrac?: number;
}): { findings: NecklaceFinding[]; back: ReturnType<typeof backArcSupport>; under: number; through: number; wrong: number } {
  const tol = o.tol ?? 0.0015, out: NecklaceFinding[] = [];
  const back = backArcSupport(o.curve, o.neck, o.support, o.radius, tol);
  if (back.onFrac < (o.onFrac ?? 0.85) || back.maxSpan > (o.maxSpan ?? 0.015))
    out.push({ code: "necklace.air-span", severity: "red", message: `back arc ${(back.onFrac * 100).toFixed(0)}% on its support (>= 85%), longest free span ${(back.maxSpan * 1000).toFixed(1)} mm (<= 15)`, value: back.maxSpan, at: back.spanAt });
  const { side, layer } = parseNecklaceLayer(o.layer);
  const li = o.layers.findIndex((l) => l.name === layer);
  if (li < 0) { out.push({ code: "necklace.layer-violation", severity: "red", message: `no layer "${layer}" at the neck`, value: 1 }); return { findings: out, back, under: 0, through: 0, wrong: 0 }; }
  const below = o.layers.slice(0, side === "over" ? li + 1 : li), above = o.layers.slice(side === "over" ? li + 1 : li);
  let wrong = 0, worstWrong = 0, wrongAt = -1, through = 0, worstThrough = 0, throughAt = -1, under = 0;
  o.curve.forEach((p, i) => {
    // (on the wrong side: inside a layer it should rest on; or, under L, lying on L's own face)
    for (const L of below) { const d = L.d(p[0], p[1], p[2]) - o.radius; if (d < -tol && -d > worstWrong) { worstWrong = -d; wrongAt = i; } if (d < -tol) { wrong++; break; } }
    let hidden = false;
    for (const L of above) {
      const d = L.d(p[0], p[1], p[2]);
      if (d < -o.radius) hidden = true;
      if (Math.abs(d) < o.radius) {
        const face = grad(L.d, p), sk = grad(o.skin, p), c = face[0] * sk[0] + face[1] * sk[1] + face[2] * sk[2];
        if (c > 0.7) { through++; if (o.radius - Math.abs(d) > worstThrough) { worstThrough = o.radius - Math.abs(d); throughAt = i; } }
      }
    }
    if (hidden) under++;
  });
  if (wrong) out.push({ code: "necklace.layer-violation", severity: "red", message: `${wrong} node(s) inside a layer the chain should rest on (${o.layer}), worst ${(worstWrong * 1000).toFixed(2)} mm`, value: worstWrong, at: wrongAt });
  if (through) out.push({ code: "necklace.through-cloth", severity: "red", message: `${through} node(s) through a garment's face over the chain, worst ${(worstThrough * 1000).toFixed(2)} mm`, value: worstThrough, at: throughAt });
  return { findings: out, back, under, through, wrong };
}
