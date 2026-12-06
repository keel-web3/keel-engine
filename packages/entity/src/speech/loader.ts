// Tier 2 transport: read a lexicon pack stored as a KeelHold object, in the shape of keel-sdk's readKeelManagedObject
// (packages/sdk/src/native-managed.ts): a record (digest = sha256 of the decoded bytes, byteLength, storedByteLength,
// compression 0 none / 1 gzip / 2 deflate, chunkCount), then chunkCount slugs ("carriers", at most 23,000 bytes each,
// KeelHold's castSlug limit, packages/keel/src/plan.ts CARRIER_BYTES) read by index, each with a "more" flag, concatenated
// in order to storedByteLength, decompressed with the platform DecompressionStream, length-capped, then checked against
// a sha256 the caller pinned (never the record's word alone). The source is injected; nothing here knows about RPC URLs,
// and tests pass an in-memory source.

import { sha256, toHex } from "@keel-engine/codec";

/** KeelHold's carrier limit: castSlug accepts at most this many bytes. */
export const CARRIER_BYTES = 23_000;

export interface PackObjectRecord {
  /** sha256 of the decoded bytes, 0x-prefixed hex. */
  readonly digest: string;
  readonly byteLength: number;
  readonly storedByteLength: number;
  /** 0 stored as is, 1 gzip, 2 deflate (zlib): KeelHold's codes. */
  readonly compression: number;
  readonly chunkCount: number;
}

/** The object-reading ports (an RPC adapter over KeelHold's record / slug views, or a gateway, or a test double). */
export interface PackChunkSource {
  record(id: string): Promise<PackObjectRecord>;
  /** Carrier `index` of object `id`, and whether another follows. */
  slug(id: string, index: number): Promise<readonly [bytes: Uint8Array, more: boolean]>;
}

/** What the caller trusts: the object id to read and the sha256 its decoded bytes must have. */
export interface PackPin {
  readonly id: string;
  /** sha256 of the decoded pack, 0x-prefixed lowercase hex. */
  readonly sha256: string;
  readonly byteLength: number;
}

export const sha256Hex = (bytes: Uint8Array): string => `0x${toHex(sha256(bytes))}`;

function concatenate(parts: readonly Uint8Array[], size: number): Uint8Array {
  const out = new Uint8Array(size);
  let offset = 0;
  for (const p of parts) {
    if (offset + p.length > size) throw new Error("Pack object length mismatch.");
    out.set(p, offset);
    offset += p.length;
  }
  if (offset !== size) throw new Error("Pack object length mismatch.");
  return out;
}

async function inflate(stored: Uint8Array, format: "gzip" | "deflate", cap: number): Promise<Uint8Array> {
  if (typeof DecompressionStream !== "function") throw new Error("DecompressionStream is unavailable.");
  const stream = new Blob([Uint8Array.from(stored).buffer]).stream().pipeThrough(new DecompressionStream(format));
  const reader = stream.getReader();
  const parts: Uint8Array[] = [];
  let total = 0;
  try {
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      total += value.length;
      if (total > cap) throw new Error("Pack decompression exceeded its committed length.");
      parts.push(value);
    }
  } finally {
    await reader.cancel().catch(() => undefined);
  }
  return concatenate(parts, total);
}

/** Read, decompress and verify one pack object. Throws on any disagreement with the pin. */
export async function readPackObject(source: PackChunkSource, pin: PackPin): Promise<Uint8Array> {
  const record = await source.record(pin.id);
  if (record.digest.toLowerCase() !== pin.sha256.toLowerCase()) throw new Error("Pack record digest is not the pinned digest.");
  if (record.byteLength !== pin.byteLength) throw new Error("Pack record length is not the pinned length.");
  const stored = record.storedByteLength;
  if (!Number.isSafeInteger(stored) || stored <= 0 || !Number.isSafeInteger(record.chunkCount) || record.chunkCount < 1 ||
    record.chunkCount > stored || stored > record.chunkCount * CARRIER_BYTES) throw new Error("Pack record is malformed.");
  const parts: Uint8Array[] = [];
  for (let i = 0; i < record.chunkCount; i += 1) {
    const [bytes, more] = await source.slug(pin.id, i);
    if (more !== (i + 1 < record.chunkCount)) throw new Error("Pack slug count mismatch.");
    if (bytes.length > CARRIER_BYTES) throw new Error("Pack slug exceeds the carrier limit.");
    parts.push(bytes);
  }
  const joined = concatenate(parts, stored);
  let decoded: Uint8Array;
  if (record.compression === 0) decoded = joined;
  else if (record.compression === 1 || record.compression === 2) decoded = await inflate(joined, record.compression === 1 ? "gzip" : "deflate", pin.byteLength);
  else throw new Error(`Pack compression ${record.compression} has no decoder here.`);
  if (decoded.length !== pin.byteLength || sha256Hex(decoded) !== pin.sha256.toLowerCase()) throw new Error("Pack digest mismatch.");
  return decoded;
}

/** Cut stored bytes into KeelHold carriers (the publish side's shape; used by tests and the dev tools). */
export function toCarriers(stored: Uint8Array): Uint8Array[] {
  const out: Uint8Array[] = [];
  for (let i = 0; i < stored.length; i += CARRIER_BYTES) out.push(stored.subarray(i, Math.min(stored.length, i + CARRIER_BYTES)));
  return out;
}

/** An in-memory PackChunkSource over stored objects (tests, previews; no network). */
export function memoryPackSource(objects: Readonly<Record<string, { readonly decoded: Uint8Array; readonly stored: Uint8Array; readonly compression: number }>>): PackChunkSource {
  return {
    record: async (id) => {
      const o = objects[id];
      if (!o) throw new Error(`No pack object ${id}.`);
      return { digest: sha256Hex(o.decoded), byteLength: o.decoded.length, storedByteLength: o.stored.length, compression: o.compression, chunkCount: Math.max(1, Math.ceil(o.stored.length / CARRIER_BYTES)) };
    },
    slug: async (id, index) => {
      const o = objects[id];
      if (!o) throw new Error(`No pack object ${id}.`);
      const carriers = toCarriers(o.stored);
      const c = carriers[index];
      if (!c) throw new Error(`No slug ${index} of ${id}.`);
      return [c, index + 1 < carriers.length] as const;
    },
  };
}

/** Resolve with `promise`, or reject after `ms` (the timer is always cleared). */
export function withTimeout<T>(promise: Promise<T>, ms: number): Promise<T> {
  let timer: ReturnType<typeof setTimeout> | undefined;
  const timeout = new Promise<never>((_, reject) => { timer = setTimeout(() => reject(new Error(`Timed out after ${ms} ms.`)), ms); });
  return Promise.race([promise, timeout]).finally(() => { if (timer !== undefined) clearTimeout(timer); });
}
