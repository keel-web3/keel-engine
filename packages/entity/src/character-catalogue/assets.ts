// Generator assets and attribute sets: what a random roll may draw, and why adding an asset never moves a seed.
//
// Two gates decide whether a seeded (random) character can roll an asset:
//   1. the asset's own `randomPick` flag (off-chain exclusivity: an asset made for one person is pinnable, never rolled);
//   2. its registration in an ATTRIBUTE SET: the append-only list the collection's contract publishes, one version per
//      registration. An asset that is in no published version can never be rolled.
// A pin (a 1/1's picks and overrides) can select any known asset either way.
//
// Seed stability (PIPELINE.md "Attribute & seed stability"): a roll is a pure function of (seed, attribute-set version).
//   - every draw has its own stream, choiceStream(seed, slot), so a new slot never disturbs an existing one;
//   - a pool is the registered entries of that slot with `since <= version`, in REGISTRATION order, each at the exact
//     recipe version it was registered with: an option added later (registered or not) never reorders, re-weights or
//     re-versions what an older version sees;
//   - a primitive is seeded only once it is registered; unregistered primitives take no draws and add no values.
// A token resolves against the version it was minted under (its metadata's `attributeSet`, default 1), forever.
import type { Catalogue } from "./registry.ts";

/** A generator asset: a recipe in a pickable node (a fez in accessories.headwear) or a primitive (a slot). */
export interface Asset {
  /** the taxonomy node it is picked in (recipes), or the primitive's own path (slots) */
  readonly slot: string;
  /** the recipe id (`<node>/<slug>`) or the primitive path */
  readonly id: string;
  readonly version: number;
  /** may a random mint roll it (once registered)? false: pin-only (made for someone) */
  readonly randomPick: boolean;
  /** who it was made for / why (plain text) */
  readonly note?: string;
}

/** One registration: `ref` is `<recipe id>@<version>` for a pick, or `prim:<path>` for a seeded primitive. */
export interface AttributeEntry { readonly slot: string; readonly ref: string }
export interface AttributeSetVersion {
  readonly version: number;
  /** what this version registers (on top of every earlier version) */
  readonly added: readonly AttributeEntry[];
  readonly note?: string;
}
/** keel.attribute-sets@1: the contract's registered attribute set, as published versions (append-only). */
export interface AttributeSets {
  readonly schema: "keel.attribute-sets@1";
  readonly collection: string;
  readonly versions: readonly AttributeSetVersion[];
}

export interface AttributeIndex {
  readonly latest: number;
  /** the version a ref was registered at (undefined: never) */
  since(ref: string): number | undefined;
  /** a pick node's pool at version v: recipe refs (`id@version`) in registration order */
  pool(slot: string, v: number): readonly string[];
  /** is this primitive seeded at version v? */
  seeded(path: string, v: number): boolean;
  /** the problems with the published list (versions must run 1, 2, 3...; nothing registered twice) */
  readonly problems: readonly string[];
}

export function attributeIndex(sets: AttributeSets): AttributeIndex {
  const problems: string[] = [];
  const since = new Map<string, number>(), bySlot = new Map<string, { ref: string; v: number }[]>();
  sets.versions.forEach((ver, i) => {
    if (ver.version !== i + 1) problems.push(`version ${ver.version} at position ${i + 1}: versions must run 1, 2, 3...`);
    for (const e of ver.added) {
      if (since.has(e.ref)) { problems.push(`${e.ref}: registered twice (v${since.get(e.ref)} and v${ver.version})`); continue; }
      since.set(e.ref, ver.version);
      if (!e.ref.startsWith("prim:")) { const l = bySlot.get(e.slot) ?? []; l.push({ ref: e.ref, v: ver.version }); bySlot.set(e.slot, l); }
    }
  });
  return {
    latest: sets.versions.length, problems,
    since: (ref) => since.get(ref),
    pool: (slot, v) => (bySlot.get(slot) ?? []).filter((e) => e.v <= v).map((e) => e.ref),
    seeded: (path, v) => { const s = since.get("prim:" + path); return s !== undefined && s <= v; },
  };
}

/** The gate a resolve applies: registered at or before v, and the asset (if listed) allows random picks. */
export interface RollGate {
  readonly index: AttributeIndex;
  readonly assets: ReadonlyMap<string, Asset>;
}
export function rollGate(sets: AttributeSets, assets: readonly Asset[] = []): RollGate {
  const index = attributeIndex(sets);
  if (index.problems.length) throw new Error(`attribute sets (${sets.collection}): ${index.problems.join("; ")}`);
  return { index, assets: new Map(assets.map((a) => [a.id, a])) };
}

/** The first attribute set of a collection, frozen from a catalogue as it stands: every recipe it knows (not planned:
 *  a recipe's rarity, not its registration, decides whether a seed draws it), in the catalogue's own order, and every
 *  primitive. Run ONCE against the published catalogue, save the JSON, never regenerate: regenerating after a change
 *  would register the change under version 1. */
export function snapshotAttributeSet(cat: Catalogue, collection: string, note = "the collection as first published"): AttributeSets {
  const added: AttributeEntry[] = [];
  for (const n of cat.nodes) if (n.pick !== "none") for (const r of cat.recipesOf(n.id)) if (r.status !== "planned") added.push({ slot: n.id, ref: `${r.id}@${r.version}` });
  for (const p of cat.primitives) added.push({ slot: p.id, ref: "prim:" + p.id });
  return { schema: "keel.attribute-sets@1", collection, versions: [{ version: 1, added, note }] };
}

/** The next version: registering `refs` (recipes as `id@version`, primitives as `prim:<path>`) on top of `sets`. The
 *  unsigned contract call publishes exactly this delta (PIPELINE.md). */
export function registerNext(sets: AttributeSets, added: readonly AttributeEntry[], note?: string): AttributeSets {
  return { ...sets, versions: [...sets.versions, { version: sets.versions.length + 1, added, ...(note ? { note } : {}) }] };
}
