// Stable seeds (scheme "v2"): seeded draws keyed by NAME, never by position, so a seed keeps its character when the
// author adds a field, adds an option to a list, or reorders a list. The same bytes on-chain: every value here is a
// keccak256 over a fixed abi.encodePacked layout and every comparison is integer, so contracts/src/StableSeed.sol
// derives identical traits. The layout (README "Stable seeds") is the contract between runtimes:
//
//   seed32      the seed as bytes32 (seedBytes32)
//   reroll      epoch == 0 ? seed32 : keccak256(seed32 ‖ uint32 epoch)
//   fieldId     keccak256(seed ‖ keccak256(stream) ‖ keccak256(path))                      field epoch 0
//               keccak256(seed ‖ keccak256(stream) ‖ keccak256(path) ‖ uint32 fieldEpoch)  field epoch > 0
//   draw n      keccak256(fieldId ‖ uint32 n)       (the n-th draw of the field; n counts from 0)
//   option key  keccak256(utf8 key text)
//   node block  keccak256(draw ‖ optionKey ‖ uint32 block): four big-endian 64-bit lanes, node j = lane j%4 of block j/4
//
// A weighted pick is rendezvous hashing over virtual nodes: an option of integer weight w owns w nodes, each a uniform
// 64-bit value; the option holding the smallest node wins (ties: the smaller key). The winner is the minimum of
// W = sum(w) i.i.d. uniforms, so option i wins with probability exactly w_i / W; adding an option of weight w moves
// exactly the seeds whose new minimum is one of its w nodes (w / (W + w) of them) and nothing else; removing one
// moves only the seeds that had it; reordering changes nothing (no index is hashed). No logarithms, no floats: the
// price is ceil(w / 4) hashes per option, so weights are small positive integers.

import { keccak256 } from "./keccak.ts";
import type { Stream, Weighted } from "./rng.ts";

/** "v1": the positional streams every generator published before stable seeds. "v2": keyed draws (this module). */
export type SeedScheme = "v1" | "v2";
export const SEED_SCHEME_V1 = "v1" as const;
export const SEED_SCHEME_V2 = "v2" as const;
/** What a seeded API uses when no scheme is named: new code gets stable seeds. */
export const SEED_SCHEME_DEFAULT: SeedScheme = SEED_SCHEME_V2;

/** The largest total weight one stable pick accepts (the cost is linear in it: ceil(w/4) hashes per option). */
export const STABLE_WEIGHT_LIMIT = 1 << 20;

const UTF8 = new TextEncoder();

/** Lower-case "0x" hex of bytes. */
export function hexOf(bytes: Uint8Array): string {
  let s = "0x";
  for (const b of bytes) s += b.toString(16).padStart(2, "0");
  return s;
}
function bytesOfHex(hex: string): Uint8Array {
  const clean = hex.slice(2).padStart(64, "0");
  const out = new Uint8Array(32);
  for (let i = 0; i < 32; i += 1) out[i] = Number.parseInt(clean.slice(2 * i, 2 * i + 2), 16);
  return out;
}
function bytesOfUint(v: bigint): Uint8Array {
  if (v < 0n || v >> 256n) throw new RangeError("A seed number must be a uint256.");
  const out = new Uint8Array(32);
  for (let i = 31; i >= 0; i -= 1) { out[i] = Number(v & 0xffn); v >>= 8n; }
  return out;
}
const uint32be = (n: number): Uint8Array => {
  if (!Number.isInteger(n) || n < 0 || n > 0xffffffff) throw new RangeError(`Expected a uint32, got ${n}.`);
  return new Uint8Array([n >>> 24, (n >>> 16) & 0xff, (n >>> 8) & 0xff, n & 0xff]);
};
function concat(...parts: Uint8Array[]): Uint8Array {
  let n = 0;
  for (const p of parts) n += p.length;
  const out = new Uint8Array(n);
  let o = 0;
  for (const p of parts) { out.set(p, o); o += p.length; }
  return out;
}
const uintOf = (b: Uint8Array): bigint => BigInt(hexOf(b));

/**
 * The seed as bytes32: 32 bytes as given; a bigint, a non-negative safe integer or a decimal digit string as a
 * big-endian uint256 (so 7, 7n and "7" are one seed: a token id); a "0x" + 1..64 hex digit string left-padded (an
 * on-chain bytes32 seed); any other string as keccak256 of its UTF-8.
 */
export function seedBytes32(seed: unknown): Uint8Array {
  if (seed instanceof Uint8Array) {
    if (seed.length !== 32) throw new TypeError("A byte seed must be 32 bytes.");
    return seed.slice();
  }
  if (typeof seed === "bigint") return bytesOfUint(seed);
  if (typeof seed === "number") {
    if (!Number.isSafeInteger(seed) || seed < 0) throw new TypeError(`A number seed must be a non-negative safe integer, got ${seed}.`);
    return bytesOfUint(BigInt(seed));
  }
  if (typeof seed === "string" && /^[0-9]{1,78}$/u.test(seed)) return bytesOfUint(BigInt(seed));
  if (typeof seed === "string") return /^0x[0-9a-fA-F]{1,64}$/u.test(seed) ? bytesOfHex(seed.toLowerCase()) : keccak256(UTF8.encode(seed));
  throw new TypeError(`A seed must be bytes32, a bigint, a number or a string, got ${typeof seed}.`);
}

/** keccak256 of a name's UTF-8 (a stream, a path, an option key): Solidity's keccak256(bytes(text)). */
export const nameId = (text: string): Uint8Array => keccak256(UTF8.encode(text));

/** A reroll: epoch 0 is the seed itself (existing results never move); any other epoch is a fresh seed. */
export function rerollSeed(seed: unknown, epoch = 0): Uint8Array {
  const s = seedBytes32(seed);
  return epoch === 0 ? s : keccak256(concat(s, uint32be(epoch)));
}

/** A field's id: keccak256(seed ‖ keccak256(stream) ‖ keccak256(path) [‖ uint32 fieldEpoch]). */
export function fieldId(seed: unknown, stream: string, path: string, fieldEpoch = 0): Uint8Array {
  const head = concat(seedBytes32(seed), nameId(stream), nameId(path));
  return keccak256(fieldEpoch === 0 ? head : concat(head, uint32be(fieldEpoch)));
}

/** The n-th draw of a field: keccak256(fieldId ‖ uint32 n). */
export const drawOf = (field: Uint8Array, n: number): Uint8Array => keccak256(concat(field, uint32be(n)));

/** The text an option is keyed by: a string itself, a number/boolean/bigint as String(v), an array as JSON, an object by its string `id`. */
export function keyText(v: unknown): string {
  switch (typeof v) {
    case "string": return v;
    case "number": case "boolean": case "bigint": return String(v);
    case "object":
      if (Array.isArray(v)) return JSON.stringify(v);
      if (v && typeof (v as { id?: unknown }).id === "string") return (v as { id: string }).id;
  }
  throw new TypeError("A stable pick needs a key for this option: give it a string `id`, or pass a key function.");
}

/** An option's key bytes: keccak256(utf8 keyText). On-chain: keccak256(bytes(key)). */
export const optionKeyOf = (v: unknown, key?: (v: never) => string): Uint8Array => nameId(key ? key(v as never) : keyText(v));

/**
 * Weighted rendezvous over virtual nodes (see the header): the index of the winning option. `keys` are 32-byte option
 * keys, `weights` non-negative integers (an option of weight 0 never wins). Identical to StableSeed.pickKeyAt.
 */
export function rendezvous(draw: Uint8Array, keys: readonly Uint8Array[], weights: readonly number[]): number {
  if (keys.length !== weights.length) throw new RangeError("keys and weights differ in length.");
  let total = 0;
  for (const w of weights) {
    if (!Number.isInteger(w) || w < 0 || w > 0xffffffff) throw new RangeError(`A stable weight must be a uint32 integer, got ${w} (scale fractional weights to integers).`);
    total += w;
  }
  if (total === 0) throw new RangeError("A stable pick needs at least one option of positive weight.");
  if (total > STABLE_WEIGHT_LIMIT) throw new RangeError(`Total weight ${total} exceeds ${STABLE_WEIGHT_LIMIT}: each unit costs a quarter hash.`);
  const seen = new Set<string>();
  let best = -1, bestHi = 0, bestLo = 0, bestKey = "";
  const buf = new Uint8Array(68);
  buf.set(draw, 0);
  for (let i = 0; i < keys.length; i += 1) {
    const k = keys[i]!, kh = hexOf(k);
    if (seen.has(kh)) throw new RangeError(`Two options share the key ${kh}.`);
    seen.add(kh);
    const w = weights[i]!;
    if (w === 0) continue;
    buf.set(k, 32);
    let hi = 0xffffffff + 1, lo = 0; // above any 64-bit lane
    for (let block = 0; block * 4 < w; block += 1) {
      buf[64] = block >>> 24; buf[65] = (block >>> 16) & 0xff; buf[66] = (block >>> 8) & 0xff; buf[67] = block & 0xff;
      const h = keccak256(buf);
      const lanes = Math.min(4, w - block * 4);
      for (let l = 0; l < lanes; l += 1) {
        const o = 8 * l;
        const lh = ((h[o]! << 24) | (h[o + 1]! << 16) | (h[o + 2]! << 8) | h[o + 3]!) >>> 0;
        const ll = ((h[o + 4]! << 24) | (h[o + 5]! << 16) | (h[o + 6]! << 8) | h[o + 7]!) >>> 0;
        if (lh < hi || (lh === hi && ll < lo)) { hi = lh; lo = ll; }
      }
    }
    if (best < 0 || hi < bestHi || (hi === bestHi && (lo < bestLo || (lo === bestLo && kh < bestKey)))) { best = i; bestHi = hi; bestLo = lo; bestKey = kh; }
  }
  return best;
}

/** One field's draws. Each call takes the field's next draw (n = 0, 1, ...): sub-draws stay keyed under the field. */
export interface FieldStream extends Stream {
  /** The field's id (hex): what StableSeed.fieldId returns. */
  readonly id: string;
  /** The next draw as a uint256 (on-chain: uint256(StableSeed.drawOf(fieldId, n))). */
  u(): bigint;
  /** A float in [0, 1): the draw's top 53 bits over 2^53 (JS only: use int/chanceOf to match a contract). */
  f(): number;
  /** An integer in [a, b], inclusive, integer-exact: a + (u >> 192) * (b - a + 1) >> 64 (StableSeed.between). */
  int(a: number, b: number): number;
  /** (u >> 192) * den < num << 64 (StableSeed.chance). */
  chanceOf(num: number, den: number): boolean;
  /** Rendezvous over the options' keys, every weight 1. Order and length never matter, only membership. */
  pick<T>(list: readonly T[], key?: (v: T) => string): T;
  /** Rendezvous over the options' keys and integer weights. */
  weighted<T>(entries: Weighted<T>, key?: (v: T) => string): T;
}

export interface SeedStreamOptions {
  /** The reroll epoch of the whole seed (0: the seed itself). */
  readonly epoch?: number;
  /** Per-field reroll epochs, by path (0 or absent: none). */
  readonly fieldEpochs?: Readonly<Record<string, number>>;
}

/** A named stream of keyed fields off one seed. */
export interface SeedStream {
  /** The (rerolled) seed, hex bytes32. */
  readonly seed: string;
  readonly stream: string;
  /** The field at a path: its value never depends on any other field. */
  at(path: string, opts?: { readonly fieldEpoch?: number }): FieldStream;
  /** The same as `at`. */
  field(path: string, opts?: { readonly fieldEpoch?: number }): FieldStream;
}

/** A field stream over a field id (the low-level form; seedStream(...).at(path) is the usual way in). */
export function fieldStream(id: Uint8Array): FieldStream {
  let n = 0;
  const next = (): Uint8Array => drawOf(id, n++);
  const f = (): number => {
    const d = next();
    const hi = ((d[0]! << 24) | (d[1]! << 16) | (d[2]! << 8) | d[3]!) >>> 0;
    const lo = (((d[4]! << 24) | (d[5]! << 16) | (d[6]! << 8) | d[7]!) >>> 0) >>> 11;
    return (hi * 2097152 + lo) / 9007199254740992;
  };
  const int = (a: number, b: number): number => {
    const span = b - a + 1;
    if (!Number.isSafeInteger(a) || !Number.isSafeInteger(span) || span < 1) throw new RangeError(`int(${a}, ${b}) needs integers a <= b.`);
    const top = uintOf(next()) >> 192n;
    return a + Number((top * BigInt(span)) >> 64n);
  };
  const pickOf = <T>(values: readonly T[], weights: readonly number[], key?: (v: T) => string): T => {
    const d = next();
    const keys = values.map((v) => optionKeyOf(v, key as ((v: never) => string) | undefined));
    return values[rendezvous(d, keys, weights)]!;
  };
  return {
    id: hexOf(id),
    u: () => uintOf(next()),
    f,
    between: (a, b) => a + (b - a) * f(),
    int,
    chance: (p) => f() < p,
    chanceOf: (num, den) => {
      if (!Number.isSafeInteger(num) || !Number.isSafeInteger(den) || den <= 0 || num < 0) throw new RangeError("chanceOf needs integers num >= 0, den > 0.");
      return (uintOf(next()) >> 192n) * BigInt(den) < (BigInt(num) << 64n);
    },
    pick: <T>(list: readonly T[], key?: (v: T) => string): T => pickOf(list, list.map(() => 1), key),
    weighted: <T>(entries: Weighted<T>, key?: (v: T) => string): T => pickOf(entries.map(([v]) => v), entries.map(([, w]) => w), key),
  };
}

/**
 * seedStream(seed, "my-game.hero").at("hair").pick(["short", "long"]): keyed, reorder-proof draws. `seed` is
 * anything seedBytes32 takes (on-chain: the token's bytes32 seed).
 */
export function seedStream(seed: unknown, stream: string, opts: SeedStreamOptions = {}): SeedStream {
  const s = rerollSeed(seed, opts.epoch ?? 0);
  const at = (path: string, o: { readonly fieldEpoch?: number } = {}): FieldStream => fieldStream(fieldId(s, stream, path, o.fieldEpoch ?? opts.fieldEpochs?.[path] ?? 0));
  return { seed: hexOf(s), stream, at, field: at };
}

// ---------------------------------------------------------------- rerolls

/** One reroll action as the chain stores it: its sequence number (the action order) and the epoch it set. */
export interface RerollEntry { readonly seq: number; readonly epoch: number }
/** A range rule: token ids from..to inclusive. */
export interface RerollRange extends RerollEntry { readonly from: bigint; readonly to: bigint }
/**
 * The reroll state of a collection, as plain data (what StableSeedRerolls.sol holds): per-token entries by decimal
 * token id, range rules in the order they were made, and per-token field entries by rerollFieldKey(stream, path).
 */
export interface RerollBook {
  readonly tokens: Readonly<Record<string, RerollEntry>>;
  readonly ranges: readonly RerollRange[];
  readonly fields: Readonly<Record<string, Readonly<Record<string, RerollEntry>>>>;
}

/** A field's reroll key: keccak256(keccak256(stream) ‖ keccak256(path)), hex (StableSeed.fieldKey). */
export const rerollFieldKey = (stream: string, path: string): string => hexOf(keccak256(concat(nameId(stream), nameId(path))));

const idOf = (tokenId: bigint | number | string): bigint => BigInt(tokenId);

/**
 * A token's resolved reroll entry: of its own entry and the range rules that cover it, the latest action (highest
 * seq) wins, so "restart these ones" always restarts them, and restoring an old epoch is just a newer action.
 * (seq 0, epoch 0) when nothing applies.
 */
export function tokenReroll(book: RerollBook, tokenId: bigint | number | string): RerollEntry {
  const id = idOf(tokenId);
  let best: RerollEntry = book.tokens[id.toString()] ?? { seq: 0, epoch: 0 };
  for (let i = book.ranges.length - 1; i >= 0; i -= 1) {
    const r = book.ranges[i]!;
    if (id >= r.from && id <= r.to) { if (r.seq > best.seq) best = r; break; }
  }
  return best;
}

/** The epoch a token's seed is rerolled by. */
export const epochOf = (book: RerollBook, tokenId: bigint | number | string): number => tokenReroll(book, tokenId).epoch;

/** A field's epoch for a token: its field entry if that is newer than the token's resolved entry, else 0. */
export function fieldEpochOf(book: RerollBook, tokenId: bigint | number | string, stream: string, path: string): number {
  const e = book.fields[idOf(tokenId).toString()]?.[rerollFieldKey(stream, path)];
  return e && e.seq > tokenReroll(book, tokenId).seq ? e.epoch : 0;
}

/** A token's seed stream with its rerolls applied: the seed epoch, and every field epoch that is in force. */
export function tokenSeedStream(book: RerollBook, tokenId: bigint | number | string, seed: unknown, stream: string): SeedStream {
  const base = seedStream(seed, stream, { epoch: epochOf(book, tokenId) });
  const at = (path: string, o: { readonly fieldEpoch?: number } = {}): FieldStream => base.at(path, { fieldEpoch: o.fieldEpoch ?? fieldEpochOf(book, tokenId, stream, path) });
  return { ...base, at, field: at };
}

/**
 * A reroll book that allocates exactly as StableSeedRerolls.sol does: every action takes the next seq; every reroll
 * takes the next epoch (never reused); a restore sets a past epoch as a new action. Replay a contract's events
 * through it, in order, to render what the chain renders.
 */
export function createRerollBook(): RerollBook & {
  reroll(tokenId: bigint | number | string): number;
  rerollRange(from: bigint | number | string, to: bigint | number | string): number;
  rerollField(tokenId: bigint | number | string, stream: string, path: string): number;
  restore(tokenId: bigint | number | string, epoch: number): void;
  readonly lastEpoch: number;
} {
  const tokens: Record<string, RerollEntry> = {}, ranges: RerollRange[] = [], fields: Record<string, Record<string, RerollEntry>> = {};
  let seq = 0, last = 0;
  return {
    tokens, ranges, fields,
    get lastEpoch() { return last; },
    reroll(tokenId) { tokens[idOf(tokenId).toString()] = { seq: ++seq, epoch: ++last }; return last; },
    rerollRange(from, to) {
      const f = idOf(from), t = idOf(to);
      if (f > t) throw new RangeError("from > to");
      ranges.push({ from: f, to: t, seq: ++seq, epoch: ++last });
      return last;
    },
    rerollField(tokenId, stream, path) { (fields[idOf(tokenId).toString()] ??= {})[rerollFieldKey(stream, path)] = { seq: ++seq, epoch: ++last }; return last; },
    restore(tokenId, epoch) {
      if (!Number.isInteger(epoch) || epoch < 0 || epoch > last) throw new RangeError(`Only an epoch already used (0..${last}) can be restored.`);
      tokens[idOf(tokenId).toString()] = { seq: ++seq, epoch };
    },
  };
}
