// @keel-engine/entity/proportion: proportion bands (SKYWAY SYSTEM.md §8), for every species.
//
// A population is a node with segments, bands and links: its size driver (stature for a person, withers height for a
// cat), each segment's mean and SD at the population's mean size, the segment's correlation with size, a group whose
// members share a residual factor (the leg pieces grow together), linear links that must hold exactly (knee height =
// ankle height + shank), and ratio checks. Nothing here is human-specific; band DATA ships in the content packs
// (packs/humans, packs/animals) and registers through the character catalogue.
//
//   solve(drivers, population, seed) -> ProportionRecord   the one record every body / skeleton generator reads
//   validate(record, population)     -> z-scores, ratio and link findings, red beyond 2 SD, each with its band's file:line
//
// The model is a Gaussian factor model: cov(i,j) = rho_i rho_j s_i s_j (shared size) + gamma_g sqrt(1-rho_i^2)
// sqrt(1-rho_j^2) s_i s_j (same group) + the rest independent. solve conditions it on the drivers and the links (one
// linear-Gaussian update), so overriding one segment pulls its linked and correlated segments, and anything unset is
// derived, never guessed. A seed adds a residual drawn through the conditional covariance (Irwin-Hall normals on
// choiceStream(seed, "body.proportion.<segment>")); seeded and driven values are clamped to +-clampZ SD given size,
// unless a driver carries { outlier: true, reason }. Pure: + - * / and sqrt only, in a fixed order, so the record's
// hash is byte-identical on every engine.
import { publishedStream } from "./species.ts";

export interface SegmentBand {
  readonly id: string;
  readonly label: string;
  readonly kind: "size" | "height" | "length" | "breadth" | "depth" | "mass";
  /** metres (kilograms for kind "mass"), at the population's mean size */
  readonly mean: number;
  /** metres */
  readonly sd: number;
  /** correlation with the size driver (1 for the driver itself) */
  readonly rho: number;
  /** segments in one group share a residual factor of strength population.groups[group] */
  readonly group?: string;
  /** "<source key> <variable>", the key into population.sources */
  readonly source: string;
  /** provenance, exactly one: the table / page / row its mean (and SD) were checked against; or how it is derived
   * from verified rows; or why it could not be verified (validate floors its findings at amber) */
  readonly verified?: string;
  readonly derived?: string;
  readonly unverified?: string;
  /** where the row is written (file:line); diagnostics only, never hashed */
  readonly at?: string;
}
/** sum(k * segment) = 0, held exactly by solve */
export interface Link { readonly id: string; readonly terms: Readonly<Record<string, number>>; readonly note: string; readonly at?: string }
/** num / den, each a linear combination of segments; its band comes from the population's own covariance */
export interface RatioCheck { readonly id: string; readonly label: string; readonly num: Readonly<Record<string, number>>; readonly den: Readonly<Record<string, number>>; readonly at?: string }

export interface Population {
  /** dotted species.sex.age, e.g. "human.female.adult", "cat.any.kitten-12wk" */
  readonly id: string;
  readonly title: string;
  readonly species: string;
  readonly sex: "female" | "male" | "any";
  readonly age: string;
  readonly years?: readonly [number, number];
  /** the size driver's segment id (stature, withersHeight) */
  readonly size: string;
  readonly segments: readonly SegmentBand[];
  /** residual correlation within each group, 0..1 */
  readonly groups?: Readonly<Record<string, number>>;
  readonly links?: readonly Link[];
  readonly ratios?: readonly RatioCheck[];
  /** clamp for seeded / unflagged values, in SD given size (default 2) */
  readonly clampZ?: number;
  readonly sources: Readonly<Record<string, string>>;
  readonly note?: string;
}

/** metres; { z } = SD from the expected value given size; an explicit value past the clamp needs outlier + reason */
export type Driver = number | { readonly z: number } | { readonly value: number; readonly outlier: true; readonly reason: string };
export type Drivers = Readonly<Record<string, Driver>>;

export interface ProportionRecord {
  readonly schema: "keel.proportion@1";
  readonly population: string;
  readonly populationHash: string;
  readonly species: string;
  readonly sex: string;
  readonly age: string;
  readonly seed: string | null;
  /** the size driver's value (m) */
  readonly size: number;
  /** every segment, metres (rounded to the micrometre); a "mass" segment (mass) in kilograms */
  readonly seg: Readonly<Record<string, number>>;
  /** each segment's z given size (rounded to 1e-4) */
  readonly z: Readonly<Record<string, number>>;
  /** the drivers as solved (after clamping) */
  readonly drivers: Readonly<Record<string, number>>;
  readonly outliers: readonly { readonly id: string; readonly value: number; readonly reason: string }[];
  readonly clamped: readonly { readonly id: string; readonly from: number; readonly to: number; readonly why: "driver" | "seeded" }[];
  /** sha256 (16 hex) of the canonical record without this field */
  readonly hash: string;
}

export interface ProportionFinding {
  readonly rule: string;
  readonly id: string;
  readonly label: string;
  readonly value: number;
  readonly expected: number;
  readonly lo: number;
  readonly hi: number;
  readonly z: number;
  readonly status: "ok" | "amber" | "red";
  readonly off: string;
  readonly source: string;
  readonly at: string;
}
export interface ProportionReport {
  readonly population: string;
  readonly size: number;
  readonly findings: readonly ProportionFinding[];
  readonly red: readonly string[];
  readonly amber: readonly string[];
}

// ---------------------------------------------------------------- canonical form, hash, rows

function canonical(v: unknown): string {
  if (v === null || typeof v !== "object") return JSON.stringify(v === undefined ? null : v);
  if (Array.isArray(v)) return "[" + v.map(canonical).join(",") + "]";
  const o = v as Record<string, unknown>;
  return "{" + Object.keys(o).filter((k) => o[k] !== undefined && k !== "at").sort().map((k) => JSON.stringify(k) + ":" + canonical(o[k])).join(",") + "}";
}
/** SHA-256 (FIPS 180-4) of the UTF-8 bytes, hex: kept here so keel/entity needs no codec at runtime. */
const K = [0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2];
export function sha256Hex(text: string): string {
  const b = new TextEncoder().encode(text), len = b.length, total = ((len + 9 + 63) >> 6) << 6, m = new Uint8Array(total);
  m.set(b); m[len] = 0x80;
  const bits = len * 8; for (let i = 0; i < 8; i++) m[total - 1 - i] = Math.floor(bits / 2 ** (8 * i)) & 0xff;
  const h = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19], w = new Array<number>(64);
  const rot = (x: number, n: number) => (x >>> n) | (x << (32 - n));
  for (let o = 0; o < total; o += 64) {
    for (let i = 0; i < 16; i++) w[i] = (m[o + 4 * i]! << 24) | (m[o + 4 * i + 1]! << 16) | (m[o + 4 * i + 2]! << 8) | m[o + 4 * i + 3]!;
    for (let i = 16; i < 64; i++) { const a = w[i - 15]!, c = w[i - 2]!; w[i] = (w[i - 16]! + (rot(a, 7) ^ rot(a, 18) ^ (a >>> 3)) + w[i - 7]! + (rot(c, 17) ^ rot(c, 19) ^ (c >>> 10))) | 0; }
    let [a, bb, c, d, e, f, g, hh] = h as [number, number, number, number, number, number, number, number];
    for (let i = 0; i < 64; i++) {
      const t1 = (hh + (rot(e, 6) ^ rot(e, 11) ^ rot(e, 25)) + ((e & f) ^ (~e & g)) + K[i]! + w[i]!) | 0;
      const t2 = ((rot(a, 2) ^ rot(a, 13) ^ rot(a, 22)) + ((a & bb) ^ (a & c) ^ (bb & c))) | 0;
      hh = g; g = f; f = e; e = (d + t1) | 0; d = c; c = bb; bb = a; a = (t1 + t2) | 0;
    }
    h[0] = (h[0]! + a) | 0; h[1] = (h[1]! + bb) | 0; h[2] = (h[2]! + c) | 0; h[3] = (h[3]! + d) | 0; h[4] = (h[4]! + e) | 0; h[5] = (h[5]! + f) | 0; h[6] = (h[6]! + g) | 0; h[7] = (h[7]! + hh) | 0;
  }
  return h.map((x) => (x >>> 0).toString(16).padStart(8, "0")).join("");
}
const hashOf = (v: unknown): string => sha256Hex(canonical(v)).slice(0, 16);
/** A population's content hash (row locations excluded). */
export const populationHash = (p: Population): string => hashOf(p);

/** The file:line of the data row that called the helper `skip` frames up (for findings; never hashed). */
export function rowAt(skip = 2): string {
  const line = (new Error().stack ?? "").split("\n")[skip + 1] ?? "";
  const m = /((?:packs|packages)\/[^\s:()]+):(\d+)/.exec(line);
  return m ? `${m[1]}:${m[2]}` : "";
}

/** Check a population's shape; returns problems (empty when sound). */
export function checkPopulation(p: Population): string[] {
  const out: string[] = [], ids = new Set<string>();
  if (!/^[a-z][a-z0-9-]*\.[a-z][a-z0-9-]*\.[a-z0-9][a-z0-9-]*$/.test(p.id)) out.push(`${p.id}: id must be species.sex.age`);
  for (const s of p.segments) {
    if (ids.has(s.id)) out.push(`${p.id}: segment ${s.id} twice`);
    ids.add(s.id);
    if (!(s.mean > 0 && s.sd > 0)) out.push(`${p.id}: ${s.id} needs mean > 0 and sd > 0`);
    if (!(s.rho >= -1 && s.rho <= 1)) out.push(`${p.id}: ${s.id} rho outside [-1, 1]`);
    if (!(s.source.split(" ")[0]! in p.sources)) out.push(`${p.id}: ${s.id} cites ${s.source.split(" ")[0]}, which is not in sources`);
    if (s.group && !(s.group in (p.groups ?? {}))) out.push(`${p.id}: ${s.id} group ${s.group} has no strength`);
    if ([s.verified, s.derived, s.unverified].filter((x) => typeof x === "string" && x.length > 0).length !== 1) out.push(`${p.id}: ${s.id} needs exactly one of verified / derived / unverified`);
  }
  const size = p.segments.find((s) => s.id === p.size);
  if (!size) out.push(`${p.id}: size driver ${p.size} is not a segment`); else if (size.rho !== 1) out.push(`${p.id}: the size driver's rho must be 1`);
  for (const l of p.links ?? []) for (const k of Object.keys(l.terms)) if (!ids.has(k)) out.push(`${p.id}: link ${l.id} names ${k}`);
  for (const r of p.ratios ?? []) for (const k of [...Object.keys(r.num), ...Object.keys(r.den)]) if (!ids.has(k)) out.push(`${p.id}: ratio ${r.id} names ${k}`);
  for (const [g, v] of Object.entries(p.groups ?? {})) if (!(v >= 0 && v < 1)) out.push(`${p.id}: group ${g} strength outside [0, 1)`);
  return out;
}

// ---------------------------------------------------------------- the model

interface Model { ids: string[]; at: Map<string, number>; mu: number[]; sd: number[]; rho: number[]; cov: number[][]; s: number }
function model(p: Population): Model {
  const problems = checkPopulation(p);
  if (problems.length) throw new Error(`proportion: ${problems.join("; ")}`);
  const segs = p.segments, n = segs.length, g = p.groups ?? {};
  const ids = segs.map((x) => x.id), at = new Map(ids.map((id, i) => [id, i]));
  const mu = segs.map((x) => x.mean), sd = segs.map((x) => x.sd), rho = segs.map((x) => x.rho);
  const cov: number[][] = [];
  for (let i = 0; i < n; i++) {
    const row: number[] = [];
    for (let j = 0; j < n; j++) {
      if (i === j) { row.push(sd[i]! * sd[i]!); continue; }
      let c = rho[i]! * rho[j]! * sd[i]! * sd[j]!;
      const gi = segs[i]!.group;
      if (gi && gi === segs[j]!.group) c += g[gi]! * Math.sqrt((1 - rho[i]! * rho[i]!) * (1 - rho[j]! * rho[j]!)) * sd[i]! * sd[j]!;
      row.push(c);
    }
    cov.push(row);
  }
  return { ids, at, mu, sd, rho, cov, s: at.get(p.size)! };
}
/** expected value and SD of segment i given the size value */
function givenSize(m: Model, i: number, size: number): { mean: number; sd: number } {
  if (i === m.s) return { mean: m.mu[i]!, sd: m.sd[i]! };
  return { mean: m.mu[i]! + m.rho[i]! * (m.sd[i]! / m.sd[m.s]!) * (size - m.mu[m.s]!), sd: m.sd[i]! * Math.sqrt(1 - m.rho[i]! * m.rho[i]!) };
}

const dot = (a: readonly number[], b: readonly number[]): number => { let s = 0; for (let i = 0; i < a.length; i++) s += a[i]! * b[i]!; return s; };
/** Condition N(mu, cov) on rows a . x = y, one exact rank-one update per row (fixed order). A row already determined
 * by the earlier ones is skipped; `conflicts` lists those whose value disagrees by more than a micrometre. */
function condition(mu: number[], cov: number[][], rows: { a: number[]; y: number; id: string }[]): { mean: number[]; cov: number[][]; conflicts: string[] } {
  const n = mu.length, mean = [...mu], c = cov.map((r) => [...r]), conflicts: string[] = [];
  for (const r of rows) {
    const ca: number[] = [];
    for (let i = 0; i < n; i++) { let s = 0; for (let j = 0; j < n; j++) s += c[i]![j]! * r.a[j]!; ca.push(s); }
    const v = dot(r.a, ca), res = r.y - dot(r.a, mean);
    if (v < 1e-13) { if (Math.abs(res) > 1e-6) conflicts.push(r.id); continue; }
    for (let i = 0; i < n; i++) mean[i]! += ca[i]! * res / v;
    for (let i = 0; i < n; i++) for (let j = 0; j < n; j++) c[i]![j]! -= ca[i]! * ca[j]! / v;
  }
  return { mean, cov: c, conflicts };
}
/** Lower Cholesky factor of a positive semi-definite matrix (columns of zero variance stay zero). */
function cholesky(c: number[][]): number[][] {
  const n = c.length, L = c.map(() => new Array<number>(n).fill(0));
  for (let j = 0; j < n; j++) {
    let d = c[j]![j]!;
    for (let k = 0; k < j; k++) d -= L[j]![k]! * L[j]![k]!;
    if (d <= 1e-14) continue;
    const ljj = Math.sqrt(d);
    L[j]![j] = ljj;
    for (let i = j + 1; i < n; i++) { let s = c[i]![j]!; for (let k = 0; k < j; k++) s -= L[i]![k]! * L[j]![k]!; L[i]![j] = s / ljj; }
  }
  return L;
}
/** Irwin-Hall normal (4 uniforms, bounded +-3.46) on the segment's own stream */
const normal = (seed: string, id: string): number => { const r = publishedStream(seed, "body.proportion." + id); return (r.f() + r.f() + r.f() + r.f() - 2) * 1.7320508075688772; };
const round = (x: number, q: number): number => Math.round(x * q) / q;
const clampZ = (z: number, c: number): number => (z > c ? c : z < -c ? -c : z);

// ---------------------------------------------------------------- solve

/**
 * The segment record for one character: drivers (metres, { z } or a flagged outlier) plus the population, plus a seed
 * for the residual (null: the expected body for those drivers). Unknown driver ids throw.
 */
export function solve(drivers: Drivers, population: Population, seed: string | number | null = null): ProportionRecord {
  const m = model(population), n = m.ids.length, cz = population.clampZ ?? 2;
  const sd = seed === null ? null : String(seed);
  for (const k of Object.keys(drivers)) if (!m.at.has(k)) throw new Error(`proportion: ${population.id} has no segment ${k}`);
  const outliers: { id: string; value: number; reason: string }[] = [];
  const clamped: { id: string; from: number; to: number; why: "driver" | "seeded" }[] = [];
  const pin = (i: number, size: number, d: Driver | undefined, seeded: boolean): number | null => {
    const e = givenSize(m, i, size), id = m.ids[i]!;
    if (d === undefined) {
      if (!seeded) return null;
      const z = sd === null ? 0 : normal(sd, id), zc = clampZ(z, cz);
      if (zc !== z) clamped.push({ id, from: round(e.mean + z * e.sd, 1e6), to: round(e.mean + zc * e.sd, 1e6), why: "seeded" });
      return e.mean + zc * e.sd;
    }
    if (typeof d === "number") {
      const lo = e.mean - cz * e.sd, hi = e.mean + cz * e.sd, v = d < lo ? lo : d > hi ? hi : d;
      if (v !== d) clamped.push({ id, from: d, to: round(v, 1e6), why: "driver" });
      return v;
    }
    if ("z" in d) { const zc = clampZ(d.z, cz); if (zc !== d.z) clamped.push({ id, from: round(e.mean + d.z * e.sd, 1e6), to: round(e.mean + zc * e.sd, 1e6), why: "driver" }); return e.mean + zc * e.sd; }
    if (!d.outlier || !d.reason) throw new Error(`proportion: ${id} outlier needs outlier: true and a reason`);
    outliers.push({ id, value: d.value, reason: d.reason });
    return d.value;
  };
  // size first: it sets every other segment's expected value and clamp
  const size = pin(m.s, m.mu[m.s]!, drivers[population.size], true)!;
  const row = (i: number): number[] => m.ids.map((_, j) => (j === i ? 1 : 0));
  const fixed = new Map<number, number>([[m.s, size]]);
  for (let i = 0; i < n; i++) if (i !== m.s) { const v = pin(i, size, drivers[m.ids[i]!], false); if (v !== null) fixed.set(i, v); }
  const links = (population.links ?? []).map((l) => ({ a: m.ids.map((id) => l.terms[id] ?? 0), y: 0, id: `link ${l.id}` }));
  const z = m.ids.map((id, i) => (sd === null || fixed.has(i) ? 0 : normal(sd, id)));
  let x: number[] = [];
  for (let guard = 0; guard <= n; guard++) {
    const rows = [...links, ...[...fixed].sort((a, b) => a[0] - b[0]).map(([i, v]) => ({ a: row(i), y: v, id: m.ids[i]! }))];
    const c = condition(m.mu, m.cov, rows), L = cholesky(c.cov);
    if (c.conflicts.length) throw new Error(`proportion: ${population.id}: ${c.conflicts.join(", ")} over-determined by the links and the other drivers`);
    x = c.mean.map((mu0, i) => { let s = mu0; for (let k = 0; k <= i; k++) s += L[i]![k]! * z[k]!; return s; });
    // the worst free segment past its clamp is pinned to it, and the rest re-solved around it
    let worst = -1, wz = cz + 1e-9;
    for (let i = 0; i < n; i++) {
      if (fixed.has(i) || c.cov[i]![i]! < 1e-12) continue;   // (pinned, or already determined by links)
      const e = givenSize(m, i, size), zi = Math.abs((x[i]! - e.mean) / e.sd);
      if (zi > wz) { worst = i; wz = zi; }
    }
    if (worst < 0) break;
    const e = givenSize(m, worst, size), to = e.mean + (x[worst]! > e.mean ? cz : -cz) * e.sd;
    clamped.push({ id: m.ids[worst]!, from: round(x[worst]!, 1e6), to: round(to, 1e6), why: sd === null ? "driver" : "seeded" });
    fixed.set(worst, to);
  }
  const seg: Record<string, number> = {}, zs: Record<string, number> = {}, drv: Record<string, number> = {};
  m.ids.forEach((id, i) => { seg[id] = round(x[i]!, 1e6); });
  m.ids.forEach((id, i) => { const e = givenSize(m, i, seg[population.size]!); zs[id] = round((seg[id]! - e.mean) / e.sd, 1e4); });
  for (const k of m.ids) if (k in drivers) drv[k] = seg[k]!;
  const body = {
    schema: "keel.proportion@1" as const, population: population.id, populationHash: populationHash(population),
    species: population.species, sex: population.sex, age: population.age, seed: sd, size: seg[population.size]!,
    seg, z: zs, drivers: drv, outliers, clamped,
  };
  return { ...body, hash: hashOf(body) };
}
/** Recompute a record's hash (true when it matches). */
export const recordIntact = (r: ProportionRecord): boolean => { const { hash, ...body } = r; return hash === hashOf(body); };

// ---------------------------------------------------------------- validate

const combo = (m: Model, terms: Readonly<Record<string, number>>): number[] => m.ids.map((id) => terms[id] ?? 0);
const quad = (m: Model, a: number[], b: number[]): number => { let s = 0; for (let i = 0; i < a.length; i++) if (a[i]) for (let j = 0; j < b.length; j++) if (b[j]) s += a[i]! * m.cov[i]![j]! * b[j]!; return s; };
const status = (z: number, unverified = false): "ok" | "amber" | "red" => (Math.abs(z) > 2 ? "red" : Math.abs(z) > 1.5 || unverified ? "amber" : "ok");
const provenance = (b: SegmentBand): string => (b.verified ? `verified: ${b.verified}` : b.derived ? `derived: ${b.derived}` : `UNVERIFIED: ${b.unverified}`);

/**
 * z-scores (given size) for every segment the record carries, ratio checks from the population's covariance (delta
 * method) and link residuals. A measured body is { population, seg } with whatever segments were measured.
 * Red beyond 2 SD; amber beyond 1.5.
 */
export function validate(record: { readonly population: string; readonly seg: Readonly<Record<string, number>> }, population: Population): ProportionReport {
  if (record.population !== population.id) throw new Error(`proportion: record is ${record.population}, population is ${population.id}`);
  const m = model(population), seg = record.seg, size = seg[population.size];
  if (!(typeof size === "number" && size > 0)) throw new Error(`proportion: the record has no ${population.size}`);
  const src = (s: string) => { const [k, ...rest] = s.split(" "); return `[${k}] ${rest.join(" ")} -- ${population.sources[k!] ?? ""}`; };
  const findings: ProportionFinding[] = [];
  population.segments.forEach((b, i) => {
    const v = seg[b.id];
    if (typeof v !== "number" || i === m.s) return;
    const e = givenSize(m, i, size), z = (v - e.mean) / e.sd;
    findings.push({ rule: `segment:${b.id}`, id: b.id, label: b.label, value: v, expected: e.mean, lo: e.mean - 2 * e.sd, hi: e.mean + 2 * e.sd, z: round(z, 1e3), status: status(z, !!b.unverified),
      off: `${v - e.mean >= 0 ? "+" : ""}${b.kind === "mass" ? `${(v - e.mean).toFixed(1)} kg vs expected ${e.mean.toFixed(1)} kg` : `${((v - e.mean) * 100).toFixed(1)} cm vs expected ${(e.mean * 100).toFixed(1)} cm`} at ${population.size} ${(size * 100).toFixed(1)} cm${b.unverified ? " (band unverified)" : ""}`, source: `${src(b.source)} [${provenance(b)}]`, at: b.at ?? "" });
  });
  for (const r of population.ratios ?? []) {
    if (![...Object.keys(r.num), ...Object.keys(r.den)].every((k) => typeof seg[k] === "number")) continue;
    const a = combo(m, r.num), b = combo(m, r.den), vals = m.ids.map((id) => seg[id] ?? 0);
    const v = dot(a, vals) / dot(b, vals), mn = dot(a, m.mu), md = dot(b, m.mu), r0 = mn / md;
    const sdr = Math.sqrt(Math.max(quad(m, a, a) - 2 * r0 * quad(m, a, b) + r0 * r0 * quad(m, b, b), 0)) / md, z = (v - r0) / sdr;
    const unv = [...Object.keys(r.num), ...Object.keys(r.den)].filter((k) => population.segments[m.at.get(k)!]!.unverified);
    const cites = [...new Set([...Object.keys(r.num), ...Object.keys(r.den)].map((k) => population.segments[m.at.get(k)!]!.source.split(" ")[0]!))];
    findings.push({ rule: `ratio:${r.id}`, id: r.id, label: r.label, value: round(v, 1e4), expected: round(r0, 1e4), lo: round(r0 - 2 * sdr, 1e4), hi: round(r0 + 2 * sdr, 1e4), z: round(z, 1e3), status: status(z, unv.length > 0),
      off: `${v - r0 >= 0 ? "+" : ""}${(v - r0).toFixed(3)} vs ${r0.toFixed(3)}${unv.length ? ` (unverified: ${unv.join(", ")})` : ""}`, source: cites.map((k) => `[${k}] ${population.sources[k] ?? ""}`).join("; "), at: r.at ?? "" });
  }
  for (const l of population.links ?? []) {
    if (!Object.keys(l.terms).every((k) => typeof seg[k] === "number")) continue;
    const res = Object.entries(l.terms).reduce((s, [k, c]) => s + c * seg[k]!, 0), mm = Math.abs(res) * 1000;
    findings.push({ rule: `link:${l.id}`, id: l.id, label: l.note, value: round(res, 1e6), expected: 0, lo: -0.002, hi: 0.002, z: 0, status: mm > 10 ? "red" : mm > 2 ? "amber" : "ok",
      off: `${(res * 1000).toFixed(1)} mm residual`, source: "link", at: l.at ?? "" });
  }
  return { population: population.id, size, findings, red: findings.filter((f) => f.status === "red").map((f) => f.id), amber: findings.filter((f) => f.status === "amber").map((f) => f.id) };
}

// ---------------------------------------------------------------- data helpers for packs

/** A segment row in fractions of the population's mean size, SD in millimetres (records the caller's file:line). */
export type Provenance = { readonly verified: string } | { readonly derived: string } | { readonly unverified: string };
export function segmentRow(meanSize: number, id: string, label: string, kind: SegmentBand["kind"], frac: number, sdMm: number, rho: number, group: string | undefined, source: string, prov: Provenance): SegmentBand {
  return { id, label, kind, mean: round(frac * meanSize, 1e6), sd: sdMm / 1000, rho, ...(group ? { group } : {}), source, ...prov, at: rowAt(2) };
}
/** A row from a published percentile table: mean = the median (m), SD = (P95 - P5) / 3.29 (both from mm). */
export function percentileRow(id: string, label: string, kind: SegmentBand["kind"], p5: number, p50: number, p95: number, rho: number, group: string | undefined, source: string, prov: Provenance): SegmentBand {
  return { id, label, kind, mean: p50 / 1000, sd: round((p95 - p5) / 3.29, 1e3) / 1000, rho, ...(group ? { group } : {}), source, ...prov, at: rowAt(2) };
}
export const linkRow = (id: string, terms: Record<string, number>, note: string): Link => ({ id, terms, note, at: rowAt(2) });
export const ratioRow = (id: string, label: string, num: Record<string, number>, den: Record<string, number>): RatioCheck => ({ id, label, num, den, at: rowAt(2) });
