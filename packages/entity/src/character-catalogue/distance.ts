// Distance between two characters per taxonomy node, in just-noticeable differences (JND): the portrait pipeline's
// region score and its test on Her and Him. Numbers: |a - b| / the primitive's jnd (default: a 40th of its range).
// Colours: CIE76 delta E in Lab (D65) / 2.3. Enums, bools, records: 0 when equal, 3 (clearly different) when not;
// a value on one side only counts 3.
import type { Catalogue } from "./registry.ts";
import { same } from "./registry.ts";
import type { Primitive, Value } from "./types.ts";

const MISMATCH = 3;
function lab(rgb: readonly number[]): [number, number, number] {
  const [r, g, b] = rgb.map((c) => Math.max(0, Number(c) || 0)) as [number, number, number];
  const X = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047, Y = 0.2126 * r + 0.7152 * g + 0.0722 * b, Z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883;
  const f = (t: number) => (t > 0.008856 ? Math.cbrt(t) : 7.787 * t + 16 / 116);
  return [116 * f(Y) - 16, 500 * (f(X) - f(Y)), 200 * (f(Y) - f(Z))];
}
export function deltaE(a: readonly number[], b: readonly number[]): number {
  const p = lab(a), q = lab(b);
  return Math.hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]);
}

export function primitiveDistance(p: Primitive | undefined, a: Value | undefined, b: Value | undefined): number {
  if (a === undefined && b === undefined) return 0;
  if (a === undefined || b === undefined) return MISMATCH;
  if (!p) return same(a, b) ? 0 : MISMATCH;
  const t = p.type;
  if ((t.kind === "number" || t.kind === "int") && typeof a === "number" && typeof b === "number") return Math.abs(a - b) / (p.scale?.jnd ?? Math.max(1e-9, (t.hi - t.lo) / 40));
  if (t.kind === "rgb" && Array.isArray(a) && Array.isArray(b)) return deltaE(a as number[], b as number[]) / 2.3;
  if (t.kind === "tuple" && Array.isArray(a) && Array.isArray(b)) { const j = p.scale?.jnd ?? Math.max(1e-9, (t.hi - t.lo) / 40); let m = 0; for (let i = 0; i < t.length; i++) m = Math.max(m, Math.abs(Number(a[i]) - Number(b[i])) / j); return m; }
  return same(a, b) ? 0 : MISMATCH;
}

export interface RegionDistance {
  readonly node: string;
  readonly title: string;
  /** primitives compared (core ones when the node has any, else all) */
  readonly n: number;
  /** mean and worst distance, JND */
  readonly mean: number;
  readonly max: number;
  readonly worst: string | null;
  /** both picked the same recipe (null: the node takes no pick) */
  readonly pickMatch: boolean | null;
}

/** Per-node distance between two characters' values (and picks). `tier: "core"` compares what a portrait sets. */
export function regionDistances(cat: Catalogue, a: { values: ReadonlyMap<string, Value>; picks?: Readonly<Record<string, string | null>> }, b: { values: ReadonlyMap<string, Value>; picks?: Readonly<Record<string, string | null>> }, opts: { tier?: "core" | "all" } = {}): RegionDistance[] {
  const out: RegionDistance[] = [];
  for (const n of cat.nodes) {
    const ps = cat.primitivesOf(n.id);
    const recipeKeys = new Set(cat.recipesOf(n.id).flatMap((r) => Object.keys(r.sets)));
    let use = ps.length ? ps : [...recipeKeys].map((k) => cat.primitive(k)!).filter(Boolean);
    if (opts.tier !== "all" && use.some((p) => p.tier === "core")) use = use.filter((p) => p.tier === "core");
    use = use.filter((p) => a.values.has(p.id) || b.values.has(p.id));
    const strip = (r: string | null | undefined) => (r ? r.split("@")[0]! : r ?? null);
    const pickMatch = n.pick === "none" || !a.picks || !b.picks ? null : strip(a.picks[n.id]) === strip(b.picks[n.id]);
    if (!use.length && pickMatch === null) continue;
    let sum = 0, max = 0, worst: string | null = null;
    for (const p of use) { const d = primitiveDistance(p, a.values.get(p.id), b.values.get(p.id)); sum += d; if (d > max) { max = d; worst = p.id; } }
    out.push({ node: n.id, title: n.title, n: use.length, mean: use.length ? sum / use.length : 0, max, worst, pickMatch });
  }
  return out;
}
