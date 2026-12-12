// The catalogue registry: one validated table of taxonomy nodes, primitives, recipes and generators (CATALOGUE.md §3),
// and the pure functions over it: resolve a keel.character@1 document into primitive values with their provenance,
// assemble those values into the section records the generators consume, decompose a saved character back into
// picks plus overrides, explain a character, and the stage cache keys (SYSTEM §6: each stage hashes only the fields
// it reads). Fixed-order arithmetic, no time, no RNG outside choiceStream.
import { fnv1a32 } from "@keel-engine/core";
import { sha256, toHex } from "@keel-engine/codec";
import { publishedStream } from "../species.ts";
import { checkPopulation, populationHash, solve, type Driver, type Population, type ProportionRecord } from "../proportion.ts";
import type { RollGate } from "./assets.ts";
import type { CharacterDoc, Condition, Dist, Frame, Generator, Issue, Pack, Primitive, Prior, PriorRow, FlagRow, Recipe, Resolved, Source, TaxonomyNode, Value } from "./types.ts";

// ---------------------------------------------------------------- canonical JSON, equality, paths

/** Canonical JSON: sorted keys, no whitespace (the hash form; numbers as JS prints them, so float64 survives). */
export function canonical(v: unknown): string {
  if (v === null || typeof v !== "object") return JSON.stringify(v === undefined ? null : v);
  if (Array.isArray(v)) return "[" + v.map(canonical).join(",") + "]";
  const o = v as Record<string, unknown>;
  return "{" + Object.keys(o).filter((k) => o[k] !== undefined && typeof o[k] !== "function").sort().map((k) => JSON.stringify(k) + ":" + canonical(o[k])).join(",") + "}";
}
const enc = new TextEncoder();
export const hashHex = (s: string, n = 16): string => toHex(sha256(enc.encode(s))).slice(0, n);
export const same = (a: unknown, b: unknown): boolean => a === b || canonical(a) === canonical(b);
const isPlain = (v: unknown): v is Record<string, unknown> => v !== null && typeof v === "object" && !Array.isArray(v);
export const sectionOf = (path: string): string => path.split(".")[0]!;
const ancestors = (path: string): string[] => { const p = path.split("."), out: string[] = []; for (let i = p.length - 1; i > 0; i--) out.push(p.slice(0, i).join(".")); return out; };

// ---------------------------------------------------------------- primitive validation

export function validateValue(p: Primitive, v: Value): string | null {
  const t = p.type;
  const num = (x: unknown) => typeof x === "number" && Number.isFinite(x);
  switch (t.kind) {
    case "number": return !num(v) ? "not a number" : (v as number) < t.lo - 1e-12 || (v as number) > t.hi + 1e-12 ? `${v} outside [${t.lo}, ${t.hi}] ${t.unit}` : null;
    case "int": return !Number.isInteger(v) ? "not an integer" : (v as number) < t.lo || (v as number) > t.hi ? `${v} outside [${t.lo}, ${t.hi}]` : null;
    case "enum": return t.values.includes(v as string | number) ? null : `${JSON.stringify(v)} not one of ${t.values.join(", ")}`;
    case "bool": case "present": return typeof v === "boolean" ? null : "not a boolean";
    case "rgb": return Array.isArray(v) && v.length === 3 && v.every((c) => num(c) && c >= 0 && c <= (t.hi ?? 1)) ? null : `not a linear RGB in [0, ${t.hi ?? 1}]`;
    case "tuple": return Array.isArray(v) && v.length === t.length && v.every((c) => num(c) && c >= t.lo && c <= t.hi) ? null : `not a ${t.length}-tuple in [${t.lo}, ${t.hi}]`;
    case "json": return v === undefined ? "missing" : null;
  }
}

/** Clamp a value into its primitive's bounds (the portrait fitter's guard); enums snap to the nearest listed value. */
export function clampValue(p: Primitive, v: Value): Value {
  const t = p.type;
  if ((t.kind === "number" || t.kind === "int") && typeof v === "number") { const c = Math.min(t.hi, Math.max(t.lo, v)); return t.kind === "int" ? Math.round(c) : c; }
  if (t.kind === "rgb" && Array.isArray(v)) return v.map((c) => Math.min(t.hi ?? 1, Math.max(0, Number(c) || 0)));
  if (t.kind === "enum" && !t.values.includes(v as string)) return t.values[0]!;
  return v;
}

// ---------------------------------------------------------------- seeded draws

function draw(d: Dist, seed: string | number, path: string): Value {
  const r = publishedStream(seed, path);
  switch (d.kind) {
    case "const": return d.value;
    case "uniform": return d.lo + (d.hi - d.lo) * r.f();
    // (Irwin-Hall: four uniforms, pure arithmetic, bounded to +-3.46 SD)
    case "normal": return d.mean + d.sd * (r.f() + r.f() + r.f() + r.f() - 2) * 1.7320508075688772;
    case "weighted": { const tot = d.values.reduce((s, e) => s + e[1], 0); let u = r.f() * tot; for (const [v, w] of d.values) { if ((u -= w) < 0) return v; } return d.values[d.values.length - 1]![0]; }
  }
}
/** The look engineer's token-id sweep: frac(id * alpha + fnv(field)/2^32) for integer seeds. */
function spreadU(seed: string | number, field: string, fallback: number): number {
  const id = typeof seed === "number" ? seed : /^\d+$/.test(seed) ? Number(seed) : NaN;
  if (!Number.isSafeInteger(id)) return fallback;
  const v = id * 0.6180339887498949 + fnv1a32(field) / 4294967296;
  return v - Math.floor(v);
}
const seedArg = (s: string): string | number => (/^\d+$/.test(s) && Number.isSafeInteger(Number(s)) ? Number(s) : s);

// ---------------------------------------------------------------- the stage graph (SYSTEM §6)

/** Each stage and the stages whose output it reads. A stage's key folds its parents' keys in. */
export const STAGE_GRAPH: Readonly<Record<string, readonly string[]>> = {
  "body.proportion": [], "body.basis": [], "body.shape": ["body.basis", "body.proportion"], "skeleton": ["body.shape", "body.proportion"], "body.neck": ["body.shape", "body.proportion"],
  "face.shape": ["skeleton"], "skin.tone": [], "skin.marks": ["face.shape"], "face.mouth": ["face.shape", "skin.tone"],
  "hair.groom": ["face.shape"], "hair.beard": ["face.shape"],
  "wardrobe.drape": ["body.shape"], "wardrobe.material": [],
  "footwear.last": ["skeleton"], "footwear.material": [],
  "look.material": [], "look.nails": ["skeleton"], "look.eyewear": ["face.shape"], "look.headwear": ["hair.groom"],
  "performance.idle": ["skeleton"], "performance.gait": ["skeleton"],
  // SYSTEM.md §10: jewellery rests on the outer shell (accessory over outer), so it reads the drape; a watch strap reads
  // the wrist circumference from the proportion record. Tattoos are laid out on the skinned surface, then inked.
  "jewellery.fit": ["body.shape", "body.proportion", "wardrobe.drape", "hair.groom"], "jewellery.material": [],
  "tattoo.layout": ["body.shape", "body.proportion"], "tattoo.ink": ["tattoo.layout", "skin.tone"],
};

// ---------------------------------------------------------------- the catalogue

export interface Catalogue {
  readonly hash: string;
  readonly nodes: readonly TaxonomyNode[];
  readonly primitives: readonly Primitive[];
  readonly recipes: readonly Recipe[];
  readonly generators: readonly Generator[];
  readonly populations: readonly Population[];
  readonly packs: readonly { id: string; owner: string; version: string; description: string; counts: { nodes: number; primitives: number; recipes: number } }[];
  node(id: string): TaxonomyNode | undefined;
  primitive(id: string): Primitive | undefined;
  /** "id" (latest live version) or "id@v" */
  recipe(ref: string): Recipe | undefined;
  recipesOf(node: string): readonly Recipe[];
  primitivesOf(node: string): readonly Primitive[];
  children(node: string | null): readonly TaxonomyNode[];
  search(text: string): { nodes: TaxonomyNode[]; recipes: Recipe[]; primitives: Primitive[] };
  /** a recipe's values with `uses` expanded first (later wins), each with the recipe that set it */
  expand(ref: string): readonly (readonly [string, Value, string])[];
  resolve(doc: CharacterDoc): Resolved;
  assemble(r: Pick<Resolved, "values" | "order">): Record<string, unknown>;
  flatten(sections: Readonly<Record<string, unknown>>): Map<string, Value>;
  decompose(sections: Readonly<Record<string, unknown>>, frame: Frame, opts?: { engine?: string }): CharacterDoc;
  explain(r: Resolved): Explanation;
  stageKeys(r: Resolved): Record<string, string>;
  population(id: string): Population | undefined;
  /** the segment record for a resolved character: body.population + body.proportion.size / .drivers, the doc's seed */
  proportionOf(r: Resolved): { record: ProportionRecord; population: Population; skipped: string[] };
  /** every seed prior and its source; amber = unverified, or missing in a node that declares `priors` */
  priors(): readonly PriorRow[];
  /** standing known problems (Primitive.flag): red until the owner fixes them */
  flags(): readonly FlagRow[];
}

export interface Explanation {
  readonly counts: Readonly<Record<Source["kind"], number>>;
  readonly nodes: readonly { node: string; title: string; pick: string | null; pickSource: string | null; values: { id: string; value: Value; source: string }[] }[];
}

export class CatalogueError extends Error {
  readonly problems: readonly string[];
  constructor(problems: readonly string[]) { super(`catalogue: ${problems.length} problem(s):\n  ` + problems.join("\n  ")); this.problems = problems; }
}

/**
 * What a content pack registers, as its keel/catalogue.json (the engine's catalog/catalog.json carries it per module):
 * its populations (id, axis, size driver, content hash, cited sources) and recipe ids. Pure; a pack test pins the file.
 */
export function packIndex(p: Pack): Record<string, unknown> {
  return {
    schema: "keel.character-catalogue-pack@1", pack: p.id, owner: p.owner, version: p.version,
    populations: (p.populations ?? []).map((x) => ({ id: x.id, title: x.title, species: x.species, sex: x.sex, age: x.age, size: x.size, segments: x.segments.length, hash: populationHash(x), sources: Object.keys(x.sources), recipe: `population/${x.id.replace(/\./g, "-")}@1` })),
    recipes: (p.recipes ?? []).map((r) => `${r.id}@${r.version}`),
    nodes: (p.nodes ?? []).map((n) => n.id),
    primitives: (p.primitives ?? []).map((x) => x.id),
  };
}
export const packIndexText = (p: Pack): string => JSON.stringify(packIndex(p), null, 2) + "\n";

/** A pack, checked for its own shape (the registry checks it against everything else). */
export const definePack = (p: Pack): Pack => Object.freeze(p);

const priorText = (p: Prior): string => ("verified" in p ? `verified: ${p.verified}` : "derived" in p ? `derived: ${p.derived}` : `UNVERIFIED: ${p.unverified}`);
/** a prior names exactly one of verified / derived / unverified, as a non-empty string */
function priorProblems(p: Prior | undefined): string[] {
  if (p === undefined) return [];
  const keys = (["verified", "derived", "unverified"] as const).filter((k) => k in p);
  if (keys.length !== 1) return [`must name exactly one of verified / derived / unverified (has ${keys.join(", ") || "none"})`];
  const v = (p as Record<string, unknown>)[keys[0]!];
  return typeof v === "string" && v.trim() ? [] : [`${keys[0]} must be a non-empty source`];
}

export interface CatalogueOptions {
  /** the collection's attribute sets and asset flags (assets.ts): with a gate, a seed draws only what is registered at
   *  the document's attributeSet version (default 1) and allowed to be picked at random; without one, every live
   *  recipe with rarity > 0 and every defaulted primitive (the catalogue's legacy, unversioned behaviour) */
  readonly gate?: RollGate;
}
export function createCatalogue(packs: readonly Pack[], opts: CatalogueOptions = {}): Catalogue {
  const gate = opts.gate;
  const problems: string[] = [];
  const nodes: TaxonomyNode[] = [], prims: Primitive[] = [], recipes: Recipe[] = [], gens: Generator[] = [];
  const nodeBy = new Map<string, TaxonomyNode>(), primBy = new Map<string, Primitive>(), recipeBy = new Map<string, Recipe>(), latest = new Map<string, Recipe>();
  const owners = new Map<string, Set<string>>();   // node -> owners allowed (the node's owner + packs that add nodes under it)
  for (const pack of packs) {
    for (const n of pack.nodes ?? []) {
      if (nodeBy.has(n.id)) { problems.push(`node ${n.id}: registered twice (${pack.id})`); continue; }
      if (!/^[a-z][a-z0-9-]*(\.[a-z][a-z0-9-]*)*$/.test(n.id)) problems.push(`node ${n.id}: id must be lower-case dotted`);
      if (!n.description) problems.push(`node ${n.id}: no description`);
      nodeBy.set(n.id, n); nodes.push(n);
    }
  }
  for (const n of nodes) {
    if (n.parent !== null && !nodeBy.has(n.parent)) problems.push(`node ${n.id}: parent ${n.parent} is not registered`);
    owners.set(n.id, new Set([n.owner, ...(n.coOwners ?? [])]));
  }
  for (const pack of packs) {
    for (const p of pack.primitives ?? []) {
      if (primBy.has(p.id)) { problems.push(`primitive ${p.id}: registered twice (${pack.id})`); continue; }
      const n = nodeBy.get(p.node);
      if (!n) problems.push(`primitive ${p.id}: node ${p.node} is not registered`);
      else if (!owners.get(p.node)!.has(p.owner)) problems.push(`primitive ${p.id}: owner ${p.owner} does not own node ${p.node} (${n.owner})`);
      if (!/^[a-z][a-zA-Z0-9-]*(\.[a-zA-Z0-9-]+)+$/.test(p.id)) problems.push(`primitive ${p.id}: id must be a dotted document path`);
      for (const x of priorProblems(p.prior)) problems.push(`primitive ${p.id}: prior ${x}`);
      for (const a of p.allowed ?? []) for (const v of a.values) { const bad = validateValue(p, v); if (bad) problems.push(`primitive ${p.id}: allowed value ${JSON.stringify(v)} ${bad}`); }
      if (p.valid && !(p.valid.rule?.trim() && p.valid.checker?.trim())) problems.push(`primitive ${p.id}: valid needs a rule and a checker`);
      if (!(p.stage in STAGE_GRAPH)) problems.push(`primitive ${p.id}: stage ${p.stage} is not in the stage graph`);
      if (!p.description) problems.push(`primitive ${p.id}: no description`);
      if ((p.type.kind === "number" || p.type.kind === "int") && !(p.type.lo <= p.type.hi)) problems.push(`primitive ${p.id}: lo > hi`);
      primBy.set(p.id, p); prims.push(p);
    }
    for (const g of pack.generators ?? []) gens.push(g);
  }
  for (const p of prims) for (const al of p.allowed ?? []) for (const q of [al.path, ...(al.unless ? [al.unless.path] : [])]) if (!primBy.has(q)) problems.push(`primitive ${p.id}: allowed names no primitive ${q}`);
  const pops: Population[] = [], popBy = new Map<string, Population>();
  for (const pack of packs) for (const pop of pack.populations ?? []) {
    if (popBy.has(pop.id)) { problems.push(`population ${pop.id}: registered twice (${pack.id})`); continue; }
    for (const x of checkPopulation(pop)) problems.push(`population ${x} (${pack.id})`);
    popBy.set(pop.id, pop); pops.push(pop);
  }
  const popNode = nodeBy.get("population");
  if (pops.length && !popNode) problems.push("populations need the taxonomy node population");
  const popRecipes: Recipe[] = popNode ? pops.map((pop) => ({
    id: `population/${pop.id.replace(/\./g, "-")}`, version: 1, node: "population", owner: popNode.owner, status: "live", rarity: { f: 0, m: 0 },
    description: `${pop.title}: proportion bands ${pop.id} (${pop.segments.length} segments, size ${pop.size}; ${Object.keys(pop.sources).join(", ")})`,
    tags: [`species:${pop.species}`, `sex:${pop.sex}`, `age:${pop.age}`], features: [pop.title, pop.species, pop.sex, pop.age],
    sets: { "body.population": pop.id },
  })) : [];
  for (const pack of [...packs, { id: "populations", recipes: popRecipes } as Pick<Pack, "id" | "recipes">]) {
    for (const r of pack.recipes ?? []) {
      const key = `${r.id}@${r.version}`;
      if (recipeBy.has(key)) { problems.push(`recipe ${key}: registered twice (${pack.id})`); continue; }
      if (!r.id.startsWith(r.node + "/") || !/^[a-z0-9][a-z0-9.-]*$/.test(r.id.slice(r.node.length + 1))) problems.push(`recipe ${r.id}: id must be <node>/<kebab-slug>`);
      const n = nodeBy.get(r.node);
      if (!n) problems.push(`recipe ${r.id}: node ${r.node} is not registered`);
      else {
        if (n.pick === "none") problems.push(`recipe ${r.id}: node ${r.node} takes no recipes (pick: none)`);
        if (!owners.get(r.node)!.has(r.owner)) problems.push(`recipe ${r.id}: owner ${r.owner} does not own node ${r.node}`);
      }
      if (!Number.isInteger(r.version) || r.version < 1) problems.push(`recipe ${r.id}: version must be a positive integer`);
      if (!(r.rarity.f >= 0 && r.rarity.m >= 0)) problems.push(`recipe ${r.id}: rarity must be >= 0`);
      if (!r.description) problems.push(`recipe ${r.id}: no description`);
      for (const x of priorProblems(r.prior)) problems.push(`recipe ${r.id}: prior ${x}`);
      if (r.valid && !(r.valid.rule?.trim() && r.valid.checker?.trim())) problems.push(`recipe ${r.id}: valid needs a rule and a checker`);
      for (const [path, v] of Object.entries(r.sets)) {
        const p = primBy.get(path);
        if (!p) { problems.push(`recipe ${r.id}: sets ${path}, which is not a registered primitive`); continue; }
        const bad = validateValue(p, v); if (bad) problems.push(`recipe ${r.id}: ${path} ${bad}`);
      }
      for (const path of [...Object.keys(r.bias ?? {}), ...(r.open ?? [])]) if (!primBy.has(path)) problems.push(`recipe ${r.id}: open/bias ${path} is not a registered primitive`);
      recipeBy.set(key, r);
      const cur = latest.get(r.id);
      if (r.status !== "retired" && (!cur || cur.version < r.version)) latest.set(r.id, r);
    }
  }
  const recipe = (ref: string): Recipe | undefined => { const at = ref.lastIndexOf("@"); return at > 0 ? recipeBy.get(ref) : latest.get(ref); };
  for (const r of recipeBy.values()) {
    for (const u of r.uses ?? []) if (!recipe(u)) problems.push(`recipe ${r.id}: uses ${u}, which is not registered`);
    for (const q of [...(r.requires ?? []), ...(r.excludes ?? [])]) {
      if (q.startsWith("node:") && !nodeBy.has(q.slice(5))) problems.push(`recipe ${r.id}: rule ${q} names no node`);
      else if (q.startsWith("prim:") && !primBy.has(q.slice(5).split("=")[0]!)) problems.push(`recipe ${r.id}: rule ${q} names no primitive`);
      else if (!q.includes(":") && !recipe(q)) problems.push(`recipe ${r.id}: rule ${q} names no recipe`);
    }
  }
  // (no uses cycles)
  const visiting = new Set<string>(), done = new Set<string>();
  const visit = (r: Recipe, trail: string[]) => {
    const k = `${r.id}@${r.version}`;
    if (done.has(k)) return;
    if (visiting.has(k)) { problems.push(`recipe ${r.id}: uses cycle ${[...trail, r.id].join(" -> ")}`); return; }
    visiting.add(k);
    for (const u of r.uses ?? []) { const x = recipe(u); if (x) visit(x, [...trail, r.id]); }
    visiting.delete(k); done.add(k);
  };
  for (const r of recipeBy.values()) visit(r, []);
  const genSections = new Set<string>();
  for (const g of gens) { if (genSections.has(g.section)) problems.push(`generator for ${g.section}: registered twice`); genSections.add(g.section); }
  if (problems.length) throw new CatalogueError(problems);

  // generators in dependency order
  const genOrder: Generator[] = [];
  { const placed = new Set<string>(); let guard = 0; while (genOrder.length < gens.length && guard++ < 100) for (const g of gens) if (!placed.has(g.section) && (g.after ?? []).every((s) => placed.has(s) || !genSections.has(s))) { genOrder.push(g); placed.add(g.section); } }

  const primOrder = new Map(prims.map((p, i) => [p.id, i]));
  const recipesOf = (node: string) => [...latest.values()].filter((r) => r.node === node);
  const primitivesOf = (node: string) => prims.filter((p) => p.node === node);
  const hash = hashHex(canonical({ nodes, prims, recipes: [...recipeBy.values()], ...(pops.length ? { populations: pops.map(populationHash) } : {}) }));

  function expand(ref: string, seen: Set<string> = new Set()): [string, Value, string][] {
    const r = recipe(ref); if (!r) return [];
    const k = `${r.id}@${r.version}`; if (seen.has(k)) return []; seen.add(k);
    const out: [string, Value, string][] = [];
    for (const u of r.uses ?? []) out.push(...expand(u, seen));
    for (const [path, v] of Object.entries(r.sets)) out.push([path, v, k]);
    return out;
  }

  /** Does a compatibility predicate hold against the picks and values so far? */
  function holds(q: string, picks: Record<string, string | null>, values: Map<string, Value>): boolean {
    const picked = Object.values(picks).filter((x): x is string => !!x).map((x) => recipe(x)!).filter(Boolean);
    if (q.startsWith("node:")) return !!picks[q.slice(5)];
    if (q.startsWith("tag:")) return picked.some((r) => r.tags.includes(q.slice(4)));
    if (q.startsWith("prim:")) { const [path, json] = q.slice(5).split("=") as [string, string]; return values.has(path) && same(values.get(path), JSON.parse(json)); }
    return picked.some((r) => r.id === q.split("@")[0]);
  }
  const condOk = (c: Condition | undefined, values: Map<string, Value>): boolean => {
    if (!c) return true;
    const v = values.get(c.path);
    if (c.eq !== undefined) return v !== undefined && same(v, c.eq);
    if (c.ne !== undefined) return v === undefined || !same(v, c.ne);
    return true;
  };
  /** generator-backed: the node's primitives all live in sections a generator seeds (its seeded pick is the generator's) */
  const generatorBacked = (node: string): boolean => { const ps = primitivesOf(node).length ? primitivesOf(node) : recipesOf(node).flatMap((r) => Object.keys(r.sets).map((k) => primBy.get(k)!)); return ps.length > 0 && ps.every((p) => genSections.has(sectionOf(p.id))); };

  function setWithPresence(values: Map<string, Value>, sources: Map<string, Source>, path: string, v: Value, src: Source) {
    values.set(path, v); sources.set(path, src);
    for (const a of ancestors(path)) { const p = primBy.get(a); if (p?.type.kind === "present" && values.get(a) !== true) { values.set(a, true); sources.set(a, src); } }
  }

  function flatten(sections: Readonly<Record<string, unknown>>): Map<string, Value> {
    const out = new Map<string, Value>();
    const walk = (path: string, v: unknown) => {
      const p = primBy.get(path);
      if (p?.type.kind === "present") { out.set(path, v !== null && v !== undefined); if (isPlain(v)) for (const [k, x] of Object.entries(v)) if (x !== undefined) walk(path + "." + k, x); return; }
      if (p || !isPlain(v) || Object.keys(v).length === 0) { out.set(path, v as Value); return; }
      for (const [k, x] of Object.entries(v)) if (x !== undefined) walk(path + "." + k, x);
    };
    for (const [s, v] of Object.entries(sections)) if (v !== undefined) walk(s, v);
    return out;
  }

  function assemble(r: Pick<Resolved, "values" | "order">): Record<string, unknown> {
    const root: Record<string, unknown> = {};
    const nulled = new Set<string>();
    for (const path of r.order) {
      if (!r.values.has(path)) continue;
      if (ancestors(path).some((a) => nulled.has(a))) continue;
      const v = r.values.get(path)!;
      const p = primBy.get(path);
      const parts = path.split(".");
      let o = root;
      for (let i = 0; i < parts.length - 1; i++) { const k = parts[i]!; if (!isPlain(o[k])) o[k] = {}; o = o[k] as Record<string, unknown>; }
      const last = parts[parts.length - 1]!;
      if (p?.type.kind === "present") { if (v === false) { o[last] = null; nulled.add(path); } else if (!isPlain(o[last])) o[last] = {}; }
      else o[last] = v;
    }
    return root;
  }

  function resolve(doc: CharacterDoc): Resolved {
    const issues: Issue[] = [];
    if (doc.schema !== "keel.character@1") issues.push({ level: "error", where: "schema", message: `not keel.character@1 (${doc.schema})` });
    if (doc.catalogue && doc.catalogue !== hash) issues.push({ level: "warn", where: "catalogue", message: `resolved against ${hash}, the document names ${doc.catalogue}` });
    const picks: Record<string, string | null> = {}, pickSource: Record<string, "doc" | "seed" | "inferred"> = {};
    for (const [node, ref] of Object.entries(doc.picks)) {
      const n = nodeBy.get(node);
      if (!n) { issues.push({ level: "error", where: `picks.${node}`, message: "no such node" }); continue; }
      if (ref !== null) { const r = recipe(ref); if (!r) { issues.push({ level: "error", where: `picks.${node}`, message: `no recipe ${ref}` }); continue; } if (r.node !== node) issues.push({ level: "error", where: `picks.${node}`, message: `${ref} belongs to ${r.node}` }); picks[node] = `${r.id}@${r.version}`; }
      else { if (n.pick === "one" && !n.optional) issues.push({ level: "error", where: `picks.${node}`, message: "this node needs a pick" }); picks[node] = null; }
      pickSource[node] = "doc";
    }
    const values = new Map<string, Value>(), sources = new Map<string, Source>(), order: string[] = [];
    const seen = new Set<string>(); const addOrder = (p: string) => { if (!seen.has(p)) { seen.add(p); order.push(p); } };
    const seed = doc.seed === null ? null : seedArg(doc.seed);
    const attrV = doc.attributeSet ?? 1;
    if (gate && attrV > gate.index.latest) issues.push({ level: "error", where: "attributeSet", message: `version ${attrV} is not published (latest ${gate.index.latest})` });
    // 1. seeded picks for nodes no generator seeds
    if (seed !== null) {
      for (const n of nodes) {
        if (n.pick !== "one" || n.id in picks || generatorBacked(n.id)) continue;
        const ok = (r: Recipe) => r.status === "live" && r.rarity[doc.frame] > 0 && (r.requires ?? []).every((q) => holds(q, picks, values)) && !(r.excludes ?? []).some((q) => holds(q, picks, values));
        // (gated: the registered pool at the token's version, in registration order, each at its registered recipe
        // version; an asset made for someone (randomPick false) never enters it)
        const cands = gate ? gate.index.pool(n.id, attrV).map((ref) => recipe(ref)).filter((r): r is Recipe => !!r && gate.assets.get(r.id)?.randomPick !== false && ok(r)) : recipesOf(n.id).filter(ok);
        if (!cands.length) continue;
        const rs = publishedStream(seed, "pick." + n.id);
        const tot = cands.reduce((s, r) => s + r.rarity[doc.frame], 0);
        let u = (n.spread ? spreadU(seed, "pick." + n.id, rs.f()) : rs.f()) * tot, pick = cands[cands.length - 1]!;
        for (const r of cands) { if ((u -= r.rarity[doc.frame]) < 0) { pick = r; break; } }
        picks[n.id] = `${pick.id}@${pick.version}`; pickSource[n.id] = "seed";
      }
    }
    // a pick (seeded or chosen) that rests on an unverified or missing prior is amber, as proportion bands are
    for (const [node, ref] of Object.entries(picks)) {
      const r = ref ? recipe(ref) : undefined; if (!r) continue;
      const row = priorRow("recipe", r, pickSource[node] === "seed");
      if (row?.status === "amber") issues.push({ level: "amber", where: `picks.${node}`, message: `${r.id}: ${row.provenance}` });
    }
    // 2. section by section: generator draw, then picks, then overrides
    const sectionsAll = new Set<string>([...genOrder.map((g) => g.section), ...prims.map((p) => sectionOf(p.id))]);
    const pickValues: [string, Value, string][] = [];
    for (const n of nodes) { const ref = picks[n.id]; if (ref) pickValues.push(...expand(ref)); }
    const assembledSoFar: Record<string, unknown> = {};
    const sectionList = [...genOrder.map((g) => g.section), ...[...sectionsAll].filter((s) => !genSections.has(s))];
    for (const section of sectionList) {
      const g = genOrder.find((x) => x.section === section);
      if (g && seed !== null) {
        const rec = g.seed(seed, doc.frame, assembledSoFar, { attributeSet: attrV });
        for (const [path, v] of flatten({ [section]: rec })) { values.set(path, v); sources.set(path, { kind: "generator", owner: section }); addOrder(path); }
      }
      for (const [path, v, from] of pickValues) if (sectionOf(path) === section) setWithPresence(values, sources, path, v, { kind: "recipe", recipe: from });
      for (const [path, v] of Object.entries(doc.overrides)) if (sectionOf(path) === section) {
        if (!primBy.has(path)) issues.push({ level: "error", where: `overrides.${path}`, message: "not a registered primitive" });
        setWithPresence(values, sources, path, v, { kind: "override" });
      }
      // generic fill: open primitives with a default (sections no generator seeds)
      if (seed !== null && !g) {
        const bias = new Map<string, Dist>();
        for (const n of nodes) { const ref = picks[n.id]; const r = ref ? recipe(ref) : undefined; for (const [k, d] of Object.entries(r?.bias ?? {})) bias.set(k, d); }
        for (const p of prims) {
          if (sectionOf(p.id) !== section || values.has(p.id)) continue;
          const d = bias.get(p.id) ?? p.default?.[doc.frame] ?? p.default?.any;
          if (!d || p.status === "draft" || !condOk(p.when, values)) continue;
          if (gate && !gate.index.seeded(p.id, attrV)) continue;   // (an unregistered slot takes no draw and adds no value)
          values.set(p.id, clampValue(p, draw(d, seed, p.id))); sources.set(p.id, { kind: "seed" });
        }
      }
      // this section, assembled for the generators that read it
      const ordSec = [...order.filter((p) => sectionOf(p) === section), ...[...values.keys()].filter((p) => sectionOf(p) === section && !seen.has(p)).sort((a, b) => (primOrder.get(a) ?? 1e9) - (primOrder.get(b) ?? 1e9))];
      const sec = assemble({ values, order: ordSec })[section];
      if (sec !== undefined) assembledSoFar[section] = sec;
    }
    // order: generator leaves first, then registration order
    for (const p of [...values.keys()].filter((k) => !seen.has(k)).sort((a, b) => (primOrder.get(a) ?? 1e9) - (primOrder.get(b) ?? 1e9))) addOrder(p);
    // 3. drop what its condition or an absent parent rules out
    for (const path of [...values.keys()]) {
      const p = primBy.get(path);
      const off = ancestors(path).some((a) => primBy.get(a)?.type.kind === "present" && values.get(a) === false);
      if (off || (p && !condOk(p.when, values))) { values.delete(path); sources.delete(path); }
    }
    // 4. validate values and compatibility
    for (const [path, v] of values) {
      const p = primBy.get(path);
      if (!p) { if (sources.get(path)?.kind === "generator") issues.push({ level: "warn", where: path, message: "a generator leaf no primitive describes" }); continue; }
      const bad = validateValue(p, v);
      if (bad && p.flag) issues.push({ level: p.flag.level === "red" ? "error" : "amber", where: path, message: `${bad} [${p.flag.level} flag, ${p.flag.owner}: ${p.flag.issue}]` });
      else if (bad) issues.push({ level: sources.get(path)?.kind === "generator" && p.tier === "detail" ? "warn" : "error", where: path, message: bad });
      for (const a of p.allowed ?? []) {
        const on = values.get(a.path), un = a.unless ? values.get(a.unless.path) : undefined;
        if (un !== undefined && a.unless!.in.some((x) => same(x, un))) continue;
        if (on !== undefined && a.in.some((x) => same(x, on)) && !a.values.some((x) => same(x, v))) issues.push({ level: "error", where: path, message: `${JSON.stringify(v)} is not legal when ${a.path} is ${JSON.stringify(on)} (allowed: ${a.values.map((x) => JSON.stringify(x)).join(", ")})` });
      }
    }
    for (const [node, ref] of Object.entries(picks)) {
      if (!ref) continue; const r = recipe(ref)!;
      for (const q of r.requires ?? []) if (!holds(q, picks, values)) issues.push({ level: "error", where: `picks.${node}`, message: `${r.id} requires ${q}` });
      for (const q of r.excludes ?? []) if (holds(q, picks, values)) issues.push({ level: "error", where: `picks.${node}`, message: `${r.id} excludes ${q}` });
    }
    // 5. picks a generator made, read back from its values (provenance only: nothing changes)
    if (seed !== null) for (const n of nodes) {
      if (n.pick !== "one" || n.id in picks || !generatorBacked(n.id)) continue;
      const best = nearest(n.id, values, attrV);
      if (best) { picks[n.id] = best; pickSource[n.id] = "inferred"; }
    }
    const res: Resolved = { doc, picks, pickSource, values, sources, order, issues };
    for (const g of genOrder) if (g.validate) { const sec = assemble(res)[g.section]; if (sec !== undefined) { let ms: readonly string[]; try { ms = g.validate(sec); } catch (e) { ms = [`section incomplete (${seed === null ? "seed null and open fields left" : "generator record malformed"}): ${(e as Error).message}`]; } for (const m of ms) issues.push({ level: "warn", where: g.section, message: m }); } }
    return res;
  }

  /** The node's recipe that agrees with the most values (ties: the earlier registered). */
  function nearest(node: string, values: ReadonlyMap<string, Value>, attrV = 1): string | null {
    let best: string | null = null, bestScore = 0;
    // (gated: only what the token's version registers can be named in its metadata)
    const list = gate ? gate.index.pool(node, attrV).map((ref) => recipe(ref)).filter((r): r is Recipe => !!r) : recipesOf(node);
    for (const r of list) {
      if (r.status === "planned") continue;
      // (a mismatch costs half a match: a bob with its own length is still a bob)
      let hit = 0, miss = 0; for (const [path, v] of expand(`${r.id}@${r.version}`)) { if (values.has(path) && same(values.get(path), v)) hit++; else miss++; }
      const s = hit - 0.5 * miss;
      if (hit > 0 && s > bestScore) { bestScore = s; best = `${r.id}@${r.version}`; }
    }
    return best;
  }

  function decompose(sections: Readonly<Record<string, unknown>>, frame: Frame, opts: { engine?: string } = {}): CharacterDoc {
    const target = flatten(sections);
    const cur = new Map<string, Value>();
    const picks: Record<string, string | null> = {};
    for (const n of nodes) {
      if (n.pick === "none") continue;   // (a "many" node holds one pick in keel.character@1; a list is @2)
      let best: string | null = null, bestGain = 0;
      for (const r of recipesOf(n.id)) {
        if (r.status === "planned") continue;
        const ex = expand(`${r.id}@${r.version}`);
        if (ex.some(([p]) => !target.has(p))) continue;   // it would add a field the character doesn't have
        let gain = 0;
        for (const [p, v] of ex) { const want = target.get(p); const had = cur.has(p) && same(cur.get(p), want); const now = same(v, want); gain += now && !had ? 1 : !now && had ? -1 : 0; }
        if (gain > bestGain) { bestGain = gain; best = `${r.id}@${r.version}`; }
      }
      if (best) { picks[n.id] = best; for (const [p, v] of expand(best)) cur.set(p, v); }
    }
    const overrides: Record<string, Value> = {};
    for (const [p, v] of target) if (!(cur.has(p) && same(cur.get(p), v))) overrides[p] = v;
    return { schema: "keel.character@1", engine: opts.engine ?? "", catalogue: hash, frame, seed: null, picks, overrides };
  }

  function explain(r: Resolved): Explanation {
    const counts: Record<Source["kind"], number> = { recipe: 0, override: 0, seed: 0, generator: 0 };
    for (const s of r.sources.values()) counts[s.kind]++;
    const byNode = new Map<string, { id: string; value: Value; source: string }[]>();
    for (const [id, v] of r.values) {
      const node = primBy.get(id)?.node ?? "(unregistered)";
      const s = r.sources.get(id)!;
      const src = s.kind === "recipe" ? s.recipe : s.kind === "generator" ? `generator:${s.owner}` : s.kind;
      (byNode.get(node) ?? byNode.set(node, []).get(node)!).push({ id, value: v, source: src });
    }
    return {
      counts,
      nodes: nodes.filter((n) => byNode.has(n.id) || r.picks[n.id] !== undefined).map((n) => ({ node: n.id, title: n.title, pick: r.picks[n.id] ?? null, pickSource: r.pickSource[n.id] ?? null, values: byNode.get(n.id) ?? [] })),
    };
  }

  function stageKeys(r: Resolved): Record<string, string> {
    const by = new Map<string, [string, Value][]>();
    for (const [id, v] of r.values) { const st = primBy.get(id)?.stage ?? `${sectionOf(id)}.unregistered`; (by.get(st) ?? by.set(st, []).get(st)!).push([id, v]); }
    const keys: Record<string, string> = {};
    const key = (st: string): string => {
      if (keys[st]) return keys[st]!;
      const own = (by.get(st) ?? []).slice().sort((a, b) => (a[0] < b[0] ? -1 : 1));
      return (keys[st] = hashHex(canonical([st, r.doc.engine, own, (STAGE_GRAPH[st] ?? []).map(key)])));
    };
    for (const st of [...Object.keys(STAGE_GRAPH), ...by.keys()]) key(st);
    return keys;
  }

  const search = (text: string) => {
    const t = text.toLowerCase(), hit = (...s: (string | readonly string[])[]) => s.flat().some((x) => x.toLowerCase().includes(t));
    return { nodes: nodes.filter((n) => hit(n.id, n.title, n.description, n.features)), recipes: [...latest.values()].filter((r) => hit(r.id, r.description, r.tags, r.features)), primitives: prims.filter((p) => hit(p.id, p.description)) };
  };

  return {
    hash, nodes, primitives: prims, recipes: [...recipeBy.values()], generators: genOrder,
    packs: packs.map((p) => ({ id: p.id, owner: p.owner, version: p.version, description: p.description, counts: { nodes: p.nodes?.length ?? 0, primitives: p.primitives?.length ?? 0, recipes: p.recipes?.length ?? 0 } })),
    node: (id) => nodeBy.get(id), primitive: (id) => primBy.get(id), recipe, recipesOf, primitivesOf,
    children: (id) => nodes.filter((n) => n.parent === id), search, expand: (ref) => expand(ref),
    resolve, assemble, flatten, decompose, explain, stageKeys,
    populations: pops, population: (id) => popBy.get(id), proportionOf, priors, flags: () => prims.filter((p) => p.flag).map((p) => ({ id: p.id, node: p.node, level: p.flag!.level, issue: p.flag!.issue, owner: p.flag!.owner })),
  };

  function priorRow(kind: PriorRow["kind"], x: Primitive | Recipe, seeded: boolean): PriorRow | undefined {
    const n = nodeBy.get(x.node);
    if (!x.prior && !(seeded && n?.priors)) return undefined;
    const status = !x.prior || "unverified" in x.prior ? "amber" : "ok";
    return { kind, id: x.id, node: x.node, owner: x.owner, status, provenance: x.prior ? priorText(x.prior) : "MISSING: seeded in a priors node without a source" };
  }
  function priors(): PriorRow[] {
    const rows: PriorRow[] = [];
    for (const p of prims) { const row = priorRow("primitive", p, !!p.default); if (row) rows.push(row); }
    for (const r of latest.values()) { const row = priorRow("recipe", r, r.status === "live" && (r.rarity.f > 0 || r.rarity.m > 0 || !!r.bias)); if (row) rows.push(row); }
    return rows;
  }
  function proportionOf(r: Resolved): { record: ProportionRecord; population: Population; skipped: string[] } {
    const id = r.values.get("body.population") ?? (r.doc.frame === "f" ? "human.female.adult" : "human.male.adult");
    const pop = popBy.get(String(id));
    if (!pop) throw new Error(`catalogue: no population ${String(id)}`);
    const raw = (r.values.get("body.proportion.drivers") ?? {}) as Record<string, Driver>, drivers: Record<string, Driver> = {}, skipped: string[] = [];
    for (const [k, v] of Object.entries(raw)) { if (pop.segments.some((x) => x.id === k)) drivers[k] = v; else skipped.push(k); }
    const size = r.values.get("body.proportion.size");
    if (typeof size === "number") drivers[pop.size] = size;
    return { record: solve(drivers, pop, r.doc.seed), population: pop, skipped };
  }
}
