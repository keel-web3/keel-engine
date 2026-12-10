// The character catalogue's three layers (pairing/character/CATALOGUE.md §1): primitives (typed, bounded fields of a
// keel.character@1 document, one owner each), recipes (named, versioned compositions of primitive values and of other
// recipes) and taxonomy nodes (the one category tree an AI classifies a portrait against). A character is recipe picks
// per node plus primitive overrides, and a seed for what both leave open.

import type { Population, Provenance } from "../proportion.ts";

/** Where a seed prior comes from (a recipe's rarity and bias, a primitive's default): exactly one of verified (the
 * table, page or row it was checked against), derived (how, from what) or unverified (what it rests on). Unverified
 * priors are amber wherever they are reported (cat.priors(), resolve issues, the viewer), as proportion bands are. */
export type Prior = Provenance;

export type Frame = "f" | "m";
/** A primitive's value: any JSON leaf (a number, a string, a bool, null, a tuple or a structured leaf). */
export type Value = number | string | boolean | null | readonly unknown[] | { readonly [k: string]: unknown };

export type PrimitiveType =
  | { readonly kind: "number"; readonly lo: number; readonly hi: number; readonly unit: string; readonly step?: number }
  | { readonly kind: "int"; readonly lo: number; readonly hi: number; readonly unit?: string }
  | { readonly kind: "enum"; readonly values: readonly (string | number)[] }
  | { readonly kind: "bool" }
  /** linear RGB, each channel 0..hi (default 1) */
  | { readonly kind: "rgb"; readonly hi?: number }
  /** an optional sub-record: false writes null at the path and drops every primitive under it */
  | { readonly kind: "present" }
  /** a numeric tuple of fixed length, each entry in [lo, hi] */
  | { readonly kind: "tuple"; readonly length: number; readonly lo: number; readonly hi: number }
  /** a structured leaf the generator owns whole (a mole list, a lens outline) */
  | { readonly kind: "json"; readonly shape: string };

/** How a person perceives a change: the distance unit for tuning, fitting and the portrait critic. */
export interface Scale {
  readonly kind: "linear" | "log" | "lstar";
  /** the smallest change a viewer notices, in the primitive's units */
  readonly jnd: number;
}

export type Dist =
  | { readonly kind: "const"; readonly value: Value }
  | { readonly kind: "uniform"; readonly lo: number; readonly hi: number }
  | { readonly kind: "normal"; readonly mean: number; readonly sd: number }
  | { readonly kind: "weighted"; readonly values: readonly (readonly [Value, number])[] };
/** A default per body frame (`any` when the frame doesn't matter). */
export type FrameDist = { readonly f?: Dist; readonly m?: Dist; readonly any?: Dist };

export interface Condition { readonly path: string; readonly eq?: Value; readonly ne?: Value }

export type Visibility = "high" | "medium" | "low" | "none";

export interface Primitive {
  /** the document path: `<section>.<field>...` (face.var.tipRotation, look.hair.dye.placement) */
  readonly id: string;
  readonly node: string;
  readonly owner: string;
  readonly type: PrimitiveType;
  readonly scale?: Scale;
  readonly default?: FrameDist;
  /** the generator stage it feeds (SYSTEM §6): its value enters only that stage's cache key */
  readonly stage: string;
  readonly when?: Condition;
  /** plain text an AI reads: what it measures, which way is more, the reference */
  readonly description: string;
  /** visibility in a 128 px render */
  readonly vis128: Visibility;
  /** core: a portrait reader should set it; detail: left to recipes and seeds */
  readonly tier: "core" | "detail";
  /** draft: registered so recipes can reference it, but no generator reads it yet; never seeded, never fitted */
  readonly status?: "draft";
  /** a standing known problem with this field, listed by cat.flags(); a value that fails validation carries it into
   *  the issue (red: the field or its generator is wrong until its owner fixes it; amber: suspect) */
  readonly flag?: { readonly level: "red" | "amber"; readonly issue: string; readonly owner: string };
  /** legal values given another field (checked by resolve: an illegal value is an error): when `path` holds one of
   *  `in`, this field must be one of `values`; `unless` lifts the rule while another field holds one of its values */
  readonly allowed?: readonly { readonly path: string; readonly in: readonly Value[]; readonly values: readonly Value[]; readonly unless?: { readonly path: string; readonly in: readonly Value[] } }[];
  /** the part of its legality the catalogue cannot see (shoe shaft geometry), in words, and the function that checks it */
  readonly valid?: { readonly rule: string; readonly checker: string };
  /** the source of `default` when it is a population prior (who has it, how often); required in a `priors` node */
  readonly prior?: Prior;
}

export type RecipeStatus = "live" | "draft" | "planned" | "retired";

export interface Recipe {
  /** `<node>/<slug>` */
  readonly id: string;
  readonly version: number;
  readonly node: string;
  readonly owner: string;
  readonly description: string;
  readonly tags: readonly string[];
  /** the visual features it implies, in a portrait reader's words */
  readonly features: readonly string[];
  /** primitive values it fixes */
  readonly sets: Readonly<Record<string, Value>>;
  /** distributions for primitives it leaves open (the seed fill and the fitter's prior) */
  readonly bias?: Readonly<Record<string, Dist>>;
  /** primitives to tune after picking it */
  readonly open?: readonly string[];
  /** recipes it composes (applied first, in order), `id` or `id@version` */
  readonly uses?: readonly string[];
  /** compatibility predicates: `recipe-id`, `node:<id>` (a pick there), `tag:<t>` (some pick has it), `prim:<path>=<json>` */
  readonly requires?: readonly string[];
  readonly excludes?: readonly string[];
  /** order within a stack (wardrobe layers, headwear over hair) */
  readonly layer?: number;
  /** seed weight per frame; 0 or absent = never seeded (commission only) */
  readonly rarity: { readonly f: number; readonly m: number };
  /** when this option is physically valid (a tuck needs an opening), in words, and the function that checks it; the
   *  registry does not evaluate it: the owner's checker does, and a seed draws only options it accepts */
  readonly valid?: { readonly rule: string; readonly checker: string };
  /** the source of `rarity` and `bias` (a population prior); required for seeded recipes in a `priors` node */
  readonly prior?: Prior;
  readonly status: RecipeStatus;
}

export interface TaxonomyNode {
  readonly id: string;
  readonly parent: string | null;
  readonly title: string;
  readonly owner: string;
  readonly description: string;
  /** what a portrait reader looks for to classify this node */
  readonly features: readonly string[];
  /** one: a character picks one recipe; many: any number; none: the node only groups primitives (fitted, not picked) */
  readonly pick: "one" | "many" | "none";
  /** a "one" node may pick nothing (null) */
  readonly optional?: boolean;
  /** seeded picks sweep token ids with the look engineer's low-discrepancy spread */
  readonly spread?: boolean;
  /** seeded content here draws from population priors (tattoo prevalence, piercing rates): every seeded recipe
   *  (rarity > 0) and every defaulted primitive must cite a `prior`; a missing or unverified one is amber */
  readonly priors?: boolean;
  /** other generators that may register primitives and recipes here (look variety keeps the necklace P0 under the
   *  jewellery engineer's node) */
  readonly coOwners?: readonly string[];
}

/** A section a generator owns, and the generator's own seeded function (so today's seeds keep their look). */
export interface Generator {
  readonly section: string;
  /** runs before these sections' generators are read (skin reads face) */
  readonly after?: readonly string[];
  /** the section's record for a seed; `sections` holds the sections assembled before it */
  readonly seed: (seed: string | number, frame: Frame, sections: Readonly<Record<string, unknown>>, ctx?: { readonly attributeSet: number }) => unknown;
  /** the owner's validator over the assembled section (messages; empty = fine) */
  readonly validate?: (section: unknown) => readonly string[];
}

export interface Pack {
  readonly id: string;
  readonly owner: string;
  readonly version: string;
  readonly description: string;
  readonly nodes?: readonly TaxonomyNode[];
  readonly primitives?: readonly Primitive[];
  readonly recipes?: readonly Recipe[];
  readonly generators?: readonly Generator[];
  /** proportion bands (@keel-engine/entity/proportion): each becomes a recipe in node "population" */
  readonly populations?: readonly Population[];
}

/** keel.character@1 */
export interface CharacterDoc {
  readonly schema: "keel.character@1";
  /** the KEEL engine lock the character renders with */
  readonly engine: string;
  /** the catalogue hash it was resolved against */
  readonly catalogue: string;
  readonly frame: Frame;
  /** fills what picks and overrides leave open; a decimal string is a token id; null = fully explicit */
  readonly seed: string | null;
  readonly picks: Readonly<Record<string, string | null>>;
  readonly overrides: Readonly<Record<string, Value>>;
  /** the attribute-set version the seed is rolled against (assets.ts; a token's is fixed at mint); absent = 1 */
  readonly attributeSet?: number;
}

export type Source =
  | { readonly kind: "recipe"; readonly recipe: string }
  | { readonly kind: "override" }
  | { readonly kind: "seed" }
  | { readonly kind: "generator"; readonly owner: string };

export interface Resolved {
  readonly doc: CharacterDoc;
  /** node -> recipe id@version (null: explicitly nothing) */
  readonly picks: Readonly<Record<string, string | null>>;
  /** how each node's pick came about */
  readonly pickSource: Readonly<Record<string, "doc" | "seed" | "inferred">>;
  readonly values: ReadonlyMap<string, Value>;
  readonly sources: ReadonlyMap<string, Source>;
  /** leaf order per section (the generator's own order first, so assembled records are byte-identical) */
  readonly order: readonly string[];
  readonly issues: readonly Issue[];
}

/** error: the document is wrong; warn: incomplete or stale; amber: it rests on an unverified prior (ship only knowingly) */
export interface Issue { readonly level: "error" | "warn" | "amber"; readonly where: string; readonly message: string }
/** One row of cat.priors(): a seed prior and its source. */
export interface FlagRow { readonly id: string; readonly node: string; readonly level: "red" | "amber"; readonly issue: string; readonly owner: string }
export interface PriorRow { readonly kind: "recipe" | "primitive"; readonly id: string; readonly node: string; readonly owner: string; readonly status: "ok" | "amber"; readonly provenance: string }
