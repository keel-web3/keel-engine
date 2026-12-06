// Lexicon packs (keel.lexpack@1): words sorted and front-coded, pronunciations as 6-bit ARPAbet codes (arpabet.ts).
// Column layout so a byte-oriented compressor sees like next to like:
//
//   header  24 bytes  "KLX1", code width (6 or 8), 3 reserved, then u32 LE: entry count, prefix bytes, suffix bytes,
//                     code bytes
//   prefix  one byte per entry: letters shared with the previous word (0..255)
//   suffix  the rest of each word, ASCII, each ended by "\n"
//   codes   the entries' phone codes, each entry ended by code 0, packed MSB-first at the code width
//
// An entry is either a full pronunciation (stressed ARPAbet) or, in exceptions packs, a stress-only entry: the rules'
// phones are right and only the stress digits differ, so the entry carries one stress digit per vowel (escape, 0, then
// stress+1 per vowel, then 0). Pure TS, no dependencies: the same decoder runs in Node and the browser.

import { CODE_END, CODE_ESCAPE, codePhone, escapedPhone, phoneCodes } from "./arpabet.ts";

export interface LexEntry {
  readonly word: string;
  /** Full stressed pronunciation. */
  readonly phones?: readonly string[];
  /** Stress digits, one per vowel of the rules' output (stress-only entry). */
  readonly stress?: readonly number[];
}

const MAGIC = [0x4b, 0x4c, 0x58, 0x31]; // "KLX1"
const HEADER = 24;

class BitWriter {
  private bytes: number[] = [];
  private acc = 0;
  private n = 0;
  private readonly width: number;
  constructor(width: number) { this.width = width; }
  put(code: number): void {
    if (this.width === 8) { this.bytes.push(code); return; }
    this.acc = (this.acc << this.width) | code;
    this.n += this.width;
    while (this.n >= 8) { this.n -= 8; this.bytes.push((this.acc >>> this.n) & 0xff); }
    this.acc &= (1 << this.n) - 1;
  }
  finish(): Uint8Array {
    if (this.n > 0) this.bytes.push((this.acc << (8 - this.n)) & 0xff);
    return Uint8Array.from(this.bytes);
  }
}

/** Encode entries (any order; duplicates keep the first) into a pack. */
export function encodeLexPack(entries: readonly LexEntry[], { width = 6 }: { width?: 6 | 8 } = {}): Uint8Array {
  const seen = new Set<string>();
  const sorted = entries.filter((e) => (seen.has(e.word) ? false : (seen.add(e.word), true)))
    .sort((a, b) => (a.word < b.word ? -1 : a.word > b.word ? 1 : 0));
  const prefix = new Uint8Array(sorted.length);
  const suffix: number[] = [];
  const bits = new BitWriter(width);
  let prev = "";
  sorted.forEach((e, i) => {
    let k = 0;
    const max = Math.min(prev.length, e.word.length, 255);
    while (k < max && prev.charCodeAt(k) === e.word.charCodeAt(k)) k += 1;
    prefix[i] = k;
    for (let j = k; j < e.word.length; j += 1) {
      const c = e.word.charCodeAt(j);
      if (c > 0x7e || c < 0x20) throw new RangeError(`Pack words are printable ASCII: "${e.word}".`);
      suffix.push(c);
    }
    suffix.push(0x0a);
    prev = e.word;
    if (e.phones) {
      for (const p of e.phones) for (const c of phoneCodes(p)) bits.put(c);
    } else if (e.stress) {
      bits.put(CODE_ESCAPE); bits.put(CODE_END);
      for (const s of e.stress) { if (s < 0 || s > 2) throw new RangeError("Stress is 0, 1 or 2."); bits.put(s + 1); }
    } else throw new TypeError(`Entry "${e.word}" has neither phones nor stress.`);
    bits.put(CODE_END);
  });
  const codes = bits.finish();
  const out = new Uint8Array(HEADER + prefix.length + suffix.length + codes.length);
  out.set(MAGIC, 0);
  out[4] = width;
  const view = new DataView(out.buffer);
  view.setUint32(8, sorted.length, true);
  view.setUint32(12, prefix.length, true);
  view.setUint32(16, suffix.length, true);
  view.setUint32(20, codes.length, true);
  out.set(prefix, HEADER);
  out.set(suffix, HEADER + prefix.length);
  out.set(codes, HEADER + prefix.length + suffix.length);
  return out;
}

/** Decode a pack. Throws on any structural error (a pack is either whole or rejected). */
export function decodeLexPack(pack: Uint8Array): LexEntry[] {
  if (pack.length < HEADER || MAGIC.some((m, i) => pack[i] !== m)) throw new TypeError("Not a keel.lexpack@1 pack.");
  const width = pack[4]!;
  if (width !== 6 && width !== 8) throw new TypeError(`Bad code width ${width}.`);
  const view = new DataView(pack.buffer, pack.byteOffset, pack.byteLength);
  const count = view.getUint32(8, true), nPrefix = view.getUint32(12, true), nSuffix = view.getUint32(16, true), nCodes = view.getUint32(20, true);
  if (nPrefix !== count || HEADER + nPrefix + nSuffix + nCodes !== pack.length) throw new TypeError("Pack section lengths disagree.");
  const pBase = HEADER, sBase = HEADER + nPrefix, cBase = sBase + nSuffix, cEnd = cBase + nCodes;
  let s = sBase;
  let bitPos = cBase * 8;
  const read = (): number => {
    if (width === 8) { if (bitPos >= cEnd * 8) throw new TypeError("Pack codes truncated."); const v = pack[bitPos >> 3]!; bitPos += 8; return v; }
    if (bitPos + 6 > cEnd * 8) throw new TypeError("Pack codes truncated.");
    const byte = bitPos >> 3, off = bitPos & 7;
    const two = (pack[byte]! << 8) | (byte + 1 < cEnd ? pack[byte + 1]! : 0);
    bitPos += 6;
    return (two >> (10 - off)) & 63;
  };
  const out: LexEntry[] = new Array(count);
  let prev = "";
  for (let i = 0; i < count; i += 1) {
    const k = pack[pBase + i]!;
    if (k > prev.length) throw new TypeError("Pack prefix overruns the previous word.");
    let end = s;
    while (end < cBase && pack[end] !== 0x0a) end += 1;
    if (end >= cBase) throw new TypeError("Pack suffix unterminated.");
    const word = prev.slice(0, k) + String.fromCharCode(...pack.subarray(s, end));
    s = end + 1;
    prev = word;
    let code = read();
    if (code === CODE_ESCAPE) {
      const next = read();
      if (next === CODE_END) {
        const stress: number[] = [];
        for (let c = read(); c !== CODE_END; c = read()) { if (c < 1 || c > 3) throw new TypeError("Bad stress code."); stress.push(c - 1); }
        out[i] = { word, stress };
        continue;
      }
      const phones = [escapedPhone(next)];
      for (code = read(); code !== CODE_END; code = read()) phones.push(code === CODE_ESCAPE ? escapedPhone(read()) : codePhone(code));
      out[i] = { word, phones };
      continue;
    }
    const phones: string[] = [];
    for (; code !== CODE_END; code = read()) phones.push(code === CODE_ESCAPE ? escapedPhone(read()) : codePhone(code));
    out[i] = { word, phones };
  }
  if (s !== cBase) throw new TypeError("Pack suffix section has trailing bytes.");
  return out;
}
