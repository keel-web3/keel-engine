// The TypeScript side of the byte layouts and cartridge codecs: what native/keel/test/vectors/retro_ops.cpp is held to. Frames are
// drawn from each case's seed: flat patches and held bytes, so runs, copies and deltas all get used.

import { createHash } from "node:crypto";
import { ctxModelId, decodeCtxClip, decodeCtxModel, decodeFloat32Runs, decodeRetroAssetFrame, decodeRetroClipFrame, decodeRetroFrame, encodeCtxClip, encodeCtxModel, encodeFloat32Runs, encodeRetroAsset, encodeRetroClip, encodeRetroClipAdaptive, encodeRetroFrame, packBankRecords, trainCtxModel } from "../../packages/codec/src/index.ts";
import { compatibility, decodeSchema, encodeSchema, fromBase64, t, toBase64 } from "../../packages/codec/src/index.ts";
import type { CtxFrame } from "../../packages/codec/src/index.ts";
import { decodeByteColumns, encodeByteColumns } from "../../packages/codec/src/byte-columns.ts";
import { drawer, sha } from "./maths-ops.ts";
import { s, sOf, u, uOf, type Op } from "./tokens.ts";

function bytesOf(r: () => number, n: number): Uint8Array {
  const out = new Uint8Array(n);
  let held = 0;
  for (let i = 0; i < n; i += 1) {
    const x = r();
    if (x < 0.15) held = Math.floor(r() * 256);
    else if (x < 0.3) held = 0;
    out[i] = r() < 0.08 ? Math.floor(r() * 256) : held;
  }
  return out;
}
function frameRun(r: () => number, n: number): Uint8Array[] {
  const out = [bytesOf(r, 256)];
  while (out.length < n) {
    const f = out[out.length - 1]!.slice();
    for (let k = Math.floor(r() * 40); k > 0; k -= 1) f[Math.floor(r() * 256)] = Math.floor(r() * 256);
    out.push(f);
  }
  return out;
}
function floats(r: () => number, stride: number, rows: number): Uint8Array {
  const words = stride / 4, out = new Float32Array(rows * words), step = new Float32Array(words);
  let row = 0, base = new Float32Array(words);
  while (row < rows) {
    const kind = r(), span = 1 + Math.floor(r() * 12);
    for (let w = 0; w < words; w += 1) { base[w] = (r() - 0.5) * 64; step[w] = kind < 0.4 ? (Math.floor(r() * 9) - 4) / 8 : 0; }
    for (let i = 0; i < span && row < rows; i += 1, row += 1) for (let w = 0; w < words; w += 1) out[row * words + w] = kind < 0.75 ? base[w]! + step[w]! * i : (r() - 0.5) * 8;
  }
  base = new Float32Array(0);
  return new Uint8Array(out.buffer);
}
const joined = (list: ArrayLike<number>[]): Uint8Array => {
  const out = new Uint8Array(list.reduce((n, x) => n + x.length, 0));
  let at = 0;
  for (const x of list) { out.set(x as Uint8Array, at); at += x.length; }
  return out;
};
const framesHash = (list: CtxFrame[]): string => s(createHash("sha256").update(joined(list.map((f) => f.tiles))).update(list.map((f) => f.mask).join(",")).digest("hex"));

const compatCases = (): Array<[string, unknown, unknown]> => {
  const base = t.struct({ a: t.uint(8), b: t.string(), c: t.array(t.fixed(0, 1, 0.25)) });
  const open = t.extend(t.struct({ a: t.bool() }, { open: true }), { b: t.optional(t.uint(3)) });
  const named = t.enum(["x", "y", "z"], { capacity: 8 }), grown = t.enum(["x", "y", "z", "w"], { capacity: 8 });
  return [
    ["same", base, base], ["bits", t.uint(8), t.uint(9)], ["kinds", t.uint(8), t.bool()], ["grid", t.fixed(0, 1, 0.25), t.fixed(0, 2, 0.5)],
    ["fields", base, t.struct({ a: t.uint(8), b: t.string() })], ["fieldType", base, t.struct({ a: t.uint(7), b: t.string(), c: t.array(t.fixed(0, 1, 0.5)) })],
    ["ext", open, t.struct({ a: t.bool() }, { open: true })], ["enum", grown, named], ["enum2", named, grown], ["enum3", t.enum(["a", "b"]), t.enum(["a", "b", "c", "d", "e"])],
    ["enumValue", t.enum(["a", "b"]), t.enum(["a", "c"])], ["other", t.enum(["a"], { capacity: 4, other: true }), t.enum(["a"], { capacity: 8, other: true })],
    ["union", t.union("k", { a: t.struct({ x: t.uint(4) }), b: t.struct({}) }, { capacity: 4 }), t.union("k", { a: t.struct({ x: t.uint(4) }) }, { capacity: 4 })],
    ["unionTag", t.union("k", { a: t.struct({}) }), t.union("j", { a: t.struct({}) })], ["map", t.map(t.string(), t.uint(8)), t.map(t.string(), t.uint(9))],
    ["tuple", t.tuple([t.uint(1), t.bool()]), t.tuple([t.uint(1)])], ["alt", t.alt([t.uint(4), t.string()]), t.alt([t.uint(4), t.bool()])],
    ["default", t.default(t.uint(4), 1), t.default(t.uint(4), 2)], ["optional", t.optional(t.uint(4)), t.optional(t.uint(5))], ["fixedArray", t.array(t.uint(4), { length: 3 }), t.array(t.uint(4), { length: 4 })],
    ["varuint", t.varuint(), t.varuint({ k: 3 })], ["named", t.named("a", t.uint(4), { version: 1, doc: "doc" }), t.named("b", t.uint(4), { version: 2, doc: "other" })],
  ];
};

export const compatInputs = (): string[][] => compatCases().map(([, a, b]) => [toBase64(encodeSchema(a as never)), toBase64(encodeSchema(b as never))]);

export const RETRO_OPS: Record<string, Op> = {
  "codec.base64": ([seed, count]) => { const raw = bytesOf(drawer(uOf(seed!)), uOf(count!)), text = toBase64(raw); return [s(text), sha(fromBase64(text))]; },
  // A schema goes in as its own bytes, so a case can be read back by both sides.
  "codec.compat-of": ([a, b]) => {
    const c = compatibility(decodeSchema(fromBase64(sOf(a!))) as never, decodeSchema(fromBase64(sOf(b!))) as never);
    return [u(c.ok ? 1 : 0), s(c.problems.join("\n")), s(c.warnings.join("\n"))];
  },
  "codec.columns": ([seed, stride, rows, signed]) => {
    const r = drawer(uOf(seed!)), raw = bytesOf(r, uOf(stride!) * uOf(rows!)), e = encodeByteColumns(raw, uOf(stride!), uOf(signed!) === 1), back = decodeByteColumns(e, uOf(stride!), uOf(signed!) === 1);
    return [sha(raw), sha(e), sha(back)];
  },
  "codec.float-runs": ([seed, stride, rows]) => {
    const raw = floats(drawer(uOf(seed!)), uOf(stride!), uOf(rows!)), e = encodeFloat32Runs(raw, uOf(stride!));
    return e ? [u(e.length), sha(e), sha(decodeFloat32Runs(e, raw.length, uOf(stride!)))] : [u(0)];
  },
  "codec.banks": ([seed, count, bank]) => {
    const r = drawer(uOf(seed!)), records = Array.from({ length: uOf(count!) }, () => bytesOf(r, 1 + Math.floor(r() * uOf(bank!))));
    const p = packBankRecords(records, uOf(bank!));
    return [u(p.banks.length), s(p.locations.map((l) => `${l.bank}:${l.offset}`).join(",")), u(p.payloadBytes), u(p.paddingBytes), sha(joined(p.banks as Uint8Array[]))];
  },
  "retro.frame": ([seed]) => { const f = bytesOf(drawer(uOf(seed!)), 256), p = encodeRetroFrame(f); return [u(p[0]!), u(p.length), sha(p), sha(decodeRetroFrame(p))]; },
  "retro.clip": ([seed, count, views, anchor]) => {
    const list = frameRun(drawer(uOf(seed!)), uOf(count!)), c = uOf(views!) ? encodeRetroClip(list, uOf(views!), uOf(anchor!)) : encodeRetroClipAdaptive(list);
    return [sha(c.data), sha(c.offsets as never), sha(c.bases as never), sha(joined(list.map((_, i) => decodeRetroClipFrame(c, i))))];
  },
  "retro.asset": ([seed, views]) => {
    const r = drawer(uOf(seed!)), frames = frameRun(r, uOf(views!)), palette = [1, 2, 3, 4].map(() => Math.floor(r() * 32768)), shadeMasks = Uint16Array.from(frames, () => Math.floor(r() * 65536));
    const a = encodeRetroAsset({ palette, shadeMasks, frames }), last = uOf(views!) - 1, v = decodeRetroAssetFrame(a, last);
    return [u(a.length), sha(a), s(v.palette.join(",")), u(v.shadeMask), sha(v.tiles)];
  },
  "retro.ctx": ([seed, rest, turn]) => {
    const r = drawer(uOf(seed!)), list = frameRun(r, 1 + uOf(rest!) + uOf(turn!)).map((tiles) => ({ tiles, mask: r() < 0.3 ? Math.floor(r() * 65536) : 21 }));
    const key = list[0]!, restFrames = list.slice(1, 1 + uOf(rest!)), turnFrames = list.slice(1 + uOf(rest!));
    const trained = trainCtxModel([{ key, frames: restFrames }, { key, frames: turnFrames }]), model = decodeCtxModel(encodeCtxModel(trained));
    const code = encodeCtxClip({ key, rest: restFrames, turn: turnFrames }, model), back = decodeCtxClip(code, key.mask, uOf(rest!), uOf(turn!), model);
    return [sha(encodeCtxModel(trained)), u(ctxModelId(model)), u(code.rest.length), u(code.turn.length), sha(code.key), sha(code.rest), sha(code.turn), framesHash([back.key, ...back.rest, ...back.turn])];
  },
};
