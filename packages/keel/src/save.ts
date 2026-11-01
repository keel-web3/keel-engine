// keel-save@1 in TypeScript: the browser's half. native/platform/src/save.cpp is the other, and a golden line holds them equal.
// docs/SAVES.md has the bytes.

export type SaveValue = bigint | boolean | Uint8Array | string;
export interface SaveFile {
  readonly name: string;
  readonly version: number;
  readonly sequence: number;
  readonly fields: ReadonlyMap<string, SaveValue>;
}

const text = new TextEncoder();
const words = new TextDecoder();

export function saveDigest(bytes: Uint8Array): number {
  let crc = 0xffffffff;
  for (const value of bytes) {
    crc ^= value;
    for (let bit = 0; bit < 8; bit += 1) crc = (crc >>> 1) ^ (0xedb88320 & -(crc & 1));
  }
  return ~crc >>> 0;
}

export function encodeSave(save: SaveFile): Uint8Array {
  const out: number[] = [0x4b, 0x53, 0x56, 0x31];
  const u16 = (v: number) => out.push(v & 255, v >>> 8);
  const u32 = (v: number) => { u16(v & 0xffff); u16(v >>> 16); };
  const sized = (bytes: Uint8Array) => { out.push(bytes.length); out.push(...bytes); };
  u32(0); u32(save.sequence); u32(save.version);
  sized(text.encode(save.name));
  u16(save.fields.size);
  for (const [name, value] of save.fields) {
    sized(text.encode(name));
    if (typeof value === "bigint" || typeof value === "boolean") {
      const whole = BigInt.asUintN(64, typeof value === "boolean" ? (value ? 1n : 0n) : value);
      out.push(typeof value === "boolean" ? 1 : 0);
      u16(8);
      u32(Number(whole & 0xffffffffn)); u32(Number(whole >> 32n));
    } else {
      const bytes = typeof value === "string" ? text.encode(value) : value;
      out.push(typeof value === "string" ? 3 : 2);
      u16(bytes.length);
      out.push(...bytes);
    }
  }
  const whole = out.length + 4;
  for (let i = 0; i < 4; i += 1) out[4 + i] = (whole >>> (8 * i)) & 255;
  u32(saveDigest(Uint8Array.from(out)));
  return Uint8Array.from(out);
}

/** Null if the bytes are short, torn, or fail their digest. */
export function decodeSave(bytes: Uint8Array): SaveFile | null {
  if (bytes.length < 24 || words.decode(bytes.subarray(0, 4)) !== "KSV1") return null;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (view.getUint32(4, true) !== bytes.length) return null;
  const end = bytes.length - 4;
  if (view.getUint32(end, true) !== saveDigest(bytes.subarray(0, end))) return null;
  const sequence = view.getUint32(8, true), version = view.getUint32(12, true);
  let at = 16;
  const sized = () => { const n = bytes[at]!; at += 1 + n; return bytes.subarray(at - n, at); };
  const name = words.decode(sized());
  const count = view.getUint16(at, true);
  at += 2;
  const fields = new Map<string, SaveValue>();
  for (let i = 0; i < count; i += 1) {
    if (at >= end) return null;
    const field = words.decode(sized());
    const type = bytes[at]!, size = view.getUint16(at + 1, true);
    at += 3;
    if (at + size > end || type > 3 || (type <= 1 && size !== 8)) return null;
    const value = bytes.slice(at, at + size);
    if (type === 0) fields.set(field, view.getBigInt64(at, true));
    else if (type === 1) fields.set(field, view.getBigInt64(at, true) !== 0n);
    else fields.set(field, type === 2 ? value : words.decode(value));
    at += size;
  }
  return at === end ? { name, version, sequence, fields } : null;
}

/** A browser's two slots: a store is anything with get and set, such as localStorage over base64. */
export function pickSlot(slots: readonly (Uint8Array | null)[]): { save: SaveFile | null; fellBack: boolean } {
  const good = slots.map((bytes) => (bytes === null ? null : decodeSave(bytes)));
  const damaged = slots.some((bytes, i) => bytes !== null && bytes.length > 0 && good[i] === null);
  const save = good.reduce<SaveFile | null>((best, s) => (s !== null && (best === null || s.sequence > best.sequence) ? s : best), null);
  return { save, fellBack: damaged && save !== null };
}
