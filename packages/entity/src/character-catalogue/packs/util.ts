// Small builders the first-cut packs share. A generator module is passed in (never imported here), so the catalogue
// compiles on its own and each owner's pack runs wherever that owner's generator is.
import type { Dist, Recipe, Value } from "../types.ts";

// eslint-disable-next-line @typescript-eslint/no-explicit-any
export type Mod = any;

export function recipe(node: string, slug: string, owner: string, description: string, sets: Readonly<Record<string, Value>>, o: Partial<Omit<Recipe, "id" | "node" | "owner" | "description" | "sets">> = {}): Recipe {
  return { id: `${node}/${slug}`, version: 1, node, owner, description, sets, tags: o.tags ?? [], features: o.features ?? [], rarity: o.rarity ?? { f: 0, m: 0 }, status: o.status ?? "live", ...o };
}
export const slug = (s: string): string => s.toLowerCase().replace(/[^a-z0-9.]+/g, "-").replace(/^-|-$/g, "");
export const uni = (lo: number, hi: number): Dist => ({ kind: "uniform", lo, hi });
/** Flatten a record under a path prefix to { path: leaf } (a recipe that sets a whole sub-record). */
export function leavesOf(prefix: string, v: unknown, stopAt: (path: string) => boolean = () => false): Record<string, Value> {
  const out: Record<string, Value> = {};
  const walk = (p: string, x: unknown) => {
    if (x !== null && typeof x === "object" && !Array.isArray(x) && !stopAt(p)) { for (const [k, y] of Object.entries(x)) if (y !== undefined) walk(`${p}.${k}`, y); }
    else out[p] = x as Value;
  };
  walk(prefix, v);
  return out;
}
