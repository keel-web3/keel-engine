// Primitives from a generator's own records. A pack lists the core fields by hand (descriptions an AI reads, units,
// perceptual scales); derivePrimitives walks the generator's saved and seeded records to register every other leaf
// in the generator's own field order, so an assembled section is byte-identical to the record it came from.
// Union records with a `mode` field (rgb vs pigment) get `when: { path: <mode>, eq }` on their mode-only leaves;
// a field that is null in one record and a record in another becomes a `present` primitive.
import type { Primitive, PrimitiveType, Visibility } from "./types.ts";

export type PrimitiveMeta = Partial<Omit<Primitive, "id">>;
export interface DeriveOptions {
  readonly section: string;
  readonly owner: string;
  /** the records to learn leaves from; the FIRST sets the field order (put the saved Her record first) */
  readonly samples: readonly unknown[];
  /** per-path metadata (exact path), or by the first matching pattern */
  readonly meta?: Readonly<Record<string, PrimitiveMeta>>;
  readonly patterns?: readonly (readonly [RegExp, PrimitiveMeta])[];
  /** node and stage for paths no meta places */
  readonly node: (path: string) => string;
  readonly stage: (path: string) => string;
  /** paths whose whole value is one leaf (a lens outline, a mole list) */
  readonly leaves?: readonly RegExp[];
}

const isPlain = (v: unknown): v is Record<string, unknown> => v !== null && typeof v === "object" && !Array.isArray(v);

interface Seen { leaf: boolean; order: number; values: unknown[]; nulls: number; objects: number; modes: Set<string>; modePath: string | null }

export function derivePrimitives(o: DeriveOptions): Primitive[] {
  const seen = new Map<string, Seen>();
  let n = 0;
  const note = (path: string, v: unknown, mode: { path: string; value: string } | null) => {
    let s = seen.get(path);
    if (!s) seen.set(path, (s = { leaf: false, order: n++, values: [], nulls: 0, objects: 0, modes: new Set(), modePath: null }));
    if (v === null) s.nulls++; else if (isPlain(v)) s.objects++; else s.values.push(v);
    if (mode) { s.modes.add(mode.value); s.modePath = mode.path; } else s.modes.add("*");
  };
  const walk = (path: string, v: unknown, mode: { path: string; value: string } | null) => {
    const leaf = o.leaves?.some((re) => re.test(path)) || (o.meta?.[path]?.type && o.meta[path]!.type!.kind !== "present");
    if (leaf || !isPlain(v)) { note(path, v, mode); if (leaf) seen.get(path)!.leaf = true; return; }
    note(path, v, mode);
    const m = typeof v.mode === "string" ? { path: path + ".mode", value: v.mode } : mode;
    for (const [k, x] of Object.entries(v)) if (x !== undefined) walk(path + "." + k, x, k === "mode" ? mode : m);
  };
  for (const s of o.samples) walk(o.section, s, null);
  const out: Primitive[] = [];
  for (const [path, s] of [...seen].sort((a, b) => a[1].order - b[1].order)) {
    const isRecord = s.objects > 0;
    if (isRecord && s.nulls === 0 && !s.leaf) continue;   // an intermediate record, always there: not a primitive
    const meta = o.meta?.[path] ?? o.patterns?.find(([re]) => re.test(path))?.[1] ?? {};
    let type: PrimitiveType;
    if (meta.type) type = meta.type;
    else if (s.leaf) type = { kind: "json", shape: "structured" };
    else if (isRecord) type = { kind: "present" };
    else type = inferType(s.values, s.nulls > 0);
    const when = meta.when ?? (s.modePath && !s.modes.has("*") && s.modes.size === 1 ? { path: s.modePath, eq: [...s.modes][0]! } : undefined);
    const vis: Visibility = meta.vis128 ?? "low";
    out.push({
      id: path, node: meta.node ?? o.node(path), owner: meta.owner ?? o.owner, type, stage: meta.stage ?? o.stage(path),
      description: meta.description ?? `${o.owner} detail: ${path.slice(o.section.length + 1)}`,
      vis128: vis, tier: meta.tier ?? "detail",
      ...(meta.scale ? { scale: meta.scale } : {}), ...(meta.default ? { default: meta.default } : {}), ...(when ? { when } : {}), ...(meta.prior ? { prior: meta.prior } : {}), ...(meta.flag ? { flag: meta.flag } : {}), ...(meta.status ? { status: meta.status } : {}),
    });
  }
  return out;
}

function inferType(values: readonly unknown[], nullable: boolean): PrimitiveType {
  if (nullable || values.length === 0) return { kind: "json", shape: "any (null or a record)" };
  if (values.every((v) => typeof v === "boolean")) return { kind: "bool" };
  // (strings learned from samples stay open: a later seed may draw a word no sample showed; packs list vocabularies)
  if (values.every((v) => typeof v === "string")) return { kind: "json", shape: "string" };
  if (values.every((v) => typeof v === "number")) {
    const lo = Math.min(...(values as number[])), hi = Math.max(...(values as number[]));
    // (learned from samples: a loose bound; packs give exact ranges for anything a fitter tunes)
    return { kind: "number", lo: lo < 0 ? lo * 2 : 0, hi: hi > 0 ? Math.max(1, hi * 2) : 1, unit: "" };
  }
  if (values.every((v) => Array.isArray(v) && v.length === (values[0] as unknown[]).length && v.every((x) => typeof x === "number"))) {
    const all = (values as number[][]).flat();
    return { kind: "tuple", length: (values[0] as unknown[]).length, lo: Math.min(0, ...all) * 2, hi: Math.max(1, ...all) * 2 };
  }
  return { kind: "json", shape: "structured" };
}
