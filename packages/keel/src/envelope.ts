// One addressed object per module or work: docs/ENVELOPE.md. Browser-safe, like the resolver: a host hashes what it runs, so nothing here
// trusts a label. The C++ engine reads the same files through native/generate/src/envelope.cpp, and the `envelope` vectors hold them together.
//
//   manifest   keel-envelope@1, canonical JSON: id, version, contract, parts, sources
//   file       .kenv: "KENV", u32 manifest length, the manifest, then each distinct part's bytes in manifest order
//
// A part is found by digest, so two envelopes can share one, and one part can fill two names.

import { EngineError } from "./engine-errors.ts";

export const ENVELOPE_SCHEMA = "keel-envelope@1";
export const ENVELOPE_FORMS = ["js", "wasm", "native", "assets"] as const;
export type EnvelopeForm = (typeof ENVELOPE_FORMS)[number];

export interface EnvelopePart {
  /** "main", or a platform for a native part, or an asset's name. */
  readonly name: string;
  /** sha256 of the bytes, 0x and 64 hex digits. */
  readonly digest: string;
  readonly bytes: number;
}

export interface EnvelopeContract {
  /** The exported interface, by name. Every code part has to offer all of it. */
  readonly exports: readonly string[];
  /** sha256 of the vectors every code part passes, or null where the form has no code. */
  readonly vectors: string | null;
}

export interface Envelope {
  readonly schema: typeof ENVELOPE_SCHEMA;
  readonly id: string;
  readonly version: string;
  readonly contract: EnvelopeContract;
  readonly parts: Partial<Record<EnvelopeForm, readonly EnvelopePart[]>>;
  /** Part digest to the digest of what built it. */
  readonly sources: Readonly<Record<string, string>>;
}

export type EnvelopeName = "dual" | "js-only" | "wasm-only" | "asset-only" | "native-only" | "mixed";
export type Blobs = ReadonlyMap<string, Uint8Array>;

const hex = (bytes: Uint8Array) => Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
export async function sha256(bytes: Uint8Array | string): Promise<string> {
  const b = typeof bytes === "string" ? new TextEncoder().encode(bytes) : bytes;
  return `0x${hex(new Uint8Array(await crypto.subtle.digest("SHA-256", b as Uint8Array<ArrayBuffer>)))}`;
}

/** packages/replay's canonicalJson, which keel::json::canonical matches: sorted keys, no whitespace. Kept here so this stays browser-safe with no imports from a module. */
export function canonical(value: unknown): string {
  if (value === null || typeof value !== "object") return JSON.stringify(value);
  if (Array.isArray(value)) return `[${value.map(canonical).join(",")}]`;
  const o = value as Record<string, unknown>;
  return `{${Object.keys(o).sort().filter((k) => o[k] !== undefined).map((k) => `${JSON.stringify(k)}:${canonical(o[k])}`).join(",")}}`;
}

export const allParts = (e: Envelope): Array<{ form: EnvelopeForm; part: EnvelopePart }> =>
  ENVELOPE_FORMS.flatMap((form) => (e.parts[form] ?? []).map((part) => ({ form, part })));

/** A wasm part named this holds kernels, not a whole module: it runs over the js `main` part and needs it. */
export const KERNELS_PART = "kernels";
/** The js part that joins kernels to `main`. Sorts after it, and goes when the kernels do. */
export const GLUE_PART = "wasm-glue";

export function checkEnvelope(value: unknown): Envelope {
  const e = value as Envelope;
  if (e === null || typeof e !== "object" || e.schema !== ENVELOPE_SCHEMA) throw new EngineError("ENV101");
  if (typeof e.id !== "string" || typeof e.version !== "string" || typeof e.parts !== "object" || e.parts === null || typeof e.sources !== "object" || typeof e.contract !== "object") throw new EngineError("ENV105", "fields");
  const all = allParts(e);
  if (all.length === 0) throw new EngineError("ENV102", e.id);
  for (const { form, part } of all) {
    if (typeof part.name !== "string" || !/^0x[0-9a-f]{64}$/.test(part.digest) || !Number.isSafeInteger(part.bytes) || part.bytes < 0) throw new EngineError("ENV105", `${form}/${part.name}`);
    if (typeof e.sources[part.digest] !== "string") throw new EngineError("ENV108", `${form}/${part.name}`);
  }
  if (e.parts.wasm?.some((p) => p.name === KERNELS_PART) && !(e.parts.js?.some((p) => p.name === "main") && e.parts.js.some((p) => p.name === GLUE_PART))) throw new EngineError("ENV109", e.id);
  return e;
}

export const envelopeDigest = (e: Envelope): Promise<string> => sha256(canonical(e));

/** The table in docs/ENVELOPE.md: which form this is. */
export function envelopeForm(e: Envelope): EnvelopeName {
  const has = (f: EnvelopeForm) => (e.parts[f]?.length ?? 0) > 0;
  if (has("js") && has("wasm")) return "dual";
  if (has("js") && !has("native")) return "js-only";
  if (has("wasm") && !has("native")) return "wasm-only";
  if (has("native") && !has("js") && !has("wasm")) return "native-only";
  if (has("assets") && !has("js") && !has("wasm") && !has("native")) return "asset-only";
  return "mixed";
}

export interface PartInput { readonly form: EnvelopeForm; readonly name?: string; readonly bytes: Uint8Array; readonly source: string }
export interface MakeEnvelope { readonly id: string; readonly version: string; readonly contract: EnvelopeContract; readonly parts: readonly PartInput[] }

/** A manifest and the bytes it names. Same input, same bytes: order comes from the forms and names. */
export async function makeEnvelope(input: MakeEnvelope): Promise<{ envelope: Envelope; blobs: Map<string, Uint8Array> }> {
  const blobs = new Map<string, Uint8Array>();
  const parts: Partial<Record<EnvelopeForm, EnvelopePart[]>> = {};
  const sources: Record<string, string> = {};
  for (const p of input.parts) {
    const digest = await sha256(p.bytes);
    blobs.set(digest, p.bytes);
    (parts[p.form] ??= []).push({ name: p.name ?? "main", digest, bytes: p.bytes.byteLength });
    sources[digest] = p.source;
  }
  for (const list of Object.values(parts)) list.sort((a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : 0));
  return { envelope: checkEnvelope({ schema: ENVELOPE_SCHEMA, id: input.id, version: input.version, contract: input.contract, parts, sources }), blobs };
}

/** Every part's bytes hash to their digest. A host calls this before it runs anything. */
export async function verifyParts(e: Envelope, blobs: Blobs): Promise<void> {
  for (const { form, part } of allParts(e)) {
    const bytes = blobs.get(part.digest);
    if (!bytes) throw new EngineError("ENV107", `${form}/${part.name}`);
    if ((await sha256(bytes)) !== part.digest) throw new EngineError("ENV103", `${e.id} ${form}/${part.name}`);
  }
}

export async function encodeEnvelope(e: Envelope, blobs: Blobs): Promise<Uint8Array> {
  await verifyParts(e, blobs);
  const manifest = new TextEncoder().encode(canonical(e));
  const seen = new Set<string>(), body: Uint8Array[] = [];
  for (const { part } of allParts(e)) {
    if (seen.has(part.digest)) continue;
    seen.add(part.digest);
    body.push(blobs.get(part.digest)!);
  }
  const out = new Uint8Array(8 + manifest.length + body.reduce((n, b) => n + b.length, 0));
  out.set([0x4b, 0x45, 0x4e, 0x56]);
  new DataView(out.buffer).setUint32(4, manifest.length, true);
  out.set(manifest, 8);
  let at = 8 + manifest.length;
  for (const b of body) { out.set(b, at); at += b.length; }
  return out;
}

/** Reads a .kenv and hashes every part. A tampered part is refused here. */
export async function decodeEnvelope(file: Uint8Array): Promise<{ envelope: Envelope; blobs: Map<string, Uint8Array> }> {
  if (file.length < 8 || file[0] !== 0x4b || file[1] !== 0x45 || file[2] !== 0x4e || file[3] !== 0x56) throw new EngineError("ENV105", "mark");
  const length = new DataView(file.buffer, file.byteOffset, file.byteLength).getUint32(4, true);
  if (length > file.length - 8) throw new EngineError("ENV105", "manifest length");
  let parsed: unknown;
  try { parsed = JSON.parse(new TextDecoder().decode(file.subarray(8, 8 + length))); } catch (e) { throw new EngineError("ENV105", String(e)); }
  const envelope = checkEnvelope(parsed);
  const blobs = new Map<string, Uint8Array>();
  let at = 8 + length;
  for (const { form, part } of allParts(envelope)) {
    if (blobs.has(part.digest)) continue;
    if (part.bytes > file.length - at) throw new EngineError("ENV105", part.name);
    const bytes = file.subarray(at, at + part.bytes);
    at += part.bytes;
    if ((await sha256(bytes)) !== part.digest) throw new EngineError("ENV103", `${envelope.id} ${form}/${part.name}`);
    blobs.set(part.digest, bytes);
  }
  if (at !== file.length) throw new EngineError("ENV105", "trailing bytes");
  return { envelope, blobs };
}

/** Strips to the forms a target keeps. id, version and contract stay, so a stripped envelope is still the same module. */
export function stripEnvelope(e: Envelope, keep: readonly EnvelopeForm[]): Envelope {
  const parts: Partial<Record<EnvelopeForm, readonly EnvelopePart[]>> = {};
  for (const form of keep) if (e.parts[form]?.length) parts[form] = e.parts[form];
  if (!keep.includes("wasm") && parts.js) parts.js = parts.js.filter((p) => p.name !== GLUE_PART);
  const sources = Object.fromEntries(ENVELOPE_FORMS.flatMap((f) => parts[f] ?? []).map((p) => [p.digest, e.sources[p.digest]!]));
  return checkEnvelope({ ...e, parts, sources });
}

/** Refuses a change of id, version or contract, the one thing a strip may not do. */
export function checkStripped(whole: Envelope, stripped: Envelope): void {
  if (whole.id !== stripped.id || whole.version !== stripped.version || canonical(whole.contract) !== canonical(stripped.contract)) throw new EngineError("ENV106", stripped.id);
}

/** The form to run, in the target's load order. Refused at build time when it has none of them. */
export function pickForm(e: Envelope, order: readonly string[]): EnvelopeForm {
  for (const form of order) if (e.parts[form as EnvelopeForm]?.length) return form as EnvelopeForm;
  throw new EngineError("ENV104", `${e.id} is ${envelopeForm(e)}, the target runs ${order.join(", ")}`);
}
