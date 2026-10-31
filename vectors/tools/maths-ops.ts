// The TypeScript side of the rest of packages/core: what native/keel/test/vectors/maths_ops.cpp is held to. Each sweep digests
// the doubles a function gives over drawn inputs, so one case holds thousands of arguments.

import { createHash } from "node:crypto";
import { adaptTargetPalette, createMulberry32, encodeGif, fromRgb555, reduceColours, rgb555, targetProfile, curlNoise, fbm2, fnv1a32, fnv1a32Signed, hash2, hash3, loopFbm2, profile, sdBox, sdCapsule, sdCylinder, sdEllipsoid, sdHexPrism, sdLathe, sdPlanes, sdPolygon, sdSphere, sdTorus, seedTagHash, smin, srgb8ToLinear, vnoise2, wrapNoise2 } from "../../packages/core/src/index.ts";
import { d, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

export const sha = (a: Uint8Array | Float32Array | Float64Array): string => s(createHash("sha256").update(Buffer.from(a.buffer, a.byteOffset, a.byteLength)).digest("hex"));

/** The same xorshift as ops.ts's `draws`; a value in -4..4 unless the case wants 0..1. */
export function drawer(seed: number): () => number {
  let x = seed >>> 0;
  return () => {
    x ^= x << 13; x >>>= 0;
    x ^= x >>> 17;
    x ^= x << 5; x >>>= 0;
    return x / 4294967296;
  };
}
const sweep = (seed: Tokens[number], count: Tokens[number], at: (r: () => number) => number): Tokens => {
  const r = drawer(uOf(seed!)), out = new Float64Array(uOf(count!));
  for (let i = 0; i < out.length; i += 1) out[i] = at(r);
  return [sha(out)];
};

const POLY_X = [0.2, 1, 1.2, 0.6, 0.3], POLY_Y = [-1, -0.8, 0.4, 0.9, 0.2];
const PROFILE = profile([[0, -1], [0.7, -0.9], [0.5, 0.1], [0.9, 0.8], [0, 1]]);
const PLANES = [1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, -0.6, -0.6, -0.5, 0.8];

const NOISE: Record<string, (r: () => number) => number> = {
  hash2: (r) => hash2(Math.floor((r() - 0.5) * 2e6), Math.floor((r() - 0.5) * 2e6), Math.floor(r() * 1000)),
  hash3: (r) => hash3(Math.floor((r() - 0.5) * 2e6), Math.floor((r() - 0.5) * 2e6), Math.floor((r() - 0.5) * 2e6), Math.floor(r() * 1000)),
  vnoise2: (r) => vnoise2((r() - 0.5) * 200, (r() - 0.5) * 200, Math.floor(r() * 1000)),
  wrap: (r) => wrapNoise2((r() - 0.5) * 200, (r() - 0.5) * 200, 1 + Math.floor(r() * 64), Math.floor(r() * 1000)),
  fbm2: (r) => fbm2((r() - 0.5) * 200, (r() - 0.5) * 200, Math.floor(r() * 1000), 1 + Math.floor(r() * 6)),
  loop: (r) => loopFbm2((r() - 0.5) * 200, (r() - 0.5) * 200, (r() - 0.5) * 16, (r() - 0.5) * 16, r(), Math.floor(r() * 1000), 1 + Math.floor(r() * 6)),
};
const c = (r: () => number): number => (r() - 0.5) * 8;
const SDF: Record<string, (r: () => number) => number> = {
  sphere: (r) => sdSphere(c(r), c(r), c(r), r() * 2),
  box: (r) => sdBox(c(r), c(r), c(r), r() * 2, r() * 2, r() * 2, r() * 0.2),
  torus: (r) => sdTorus(c(r), c(r), c(r), r() * 2, r()),
  cylinder: (r) => sdCylinder(c(r), c(r), c(r), r() * 2, r() * 2, r() * 0.2),
  capsule: (r) => sdCapsule(c(r), c(r), c(r), c(r), c(r), c(r), c(r), c(r), c(r), r()),
  capsuleBall: (r) => { const x = c(r), y = c(r), z = c(r); return sdCapsule(c(r), c(r), c(r), x, y, z, x, y, z, r()); },
  hex: (r) => sdHexPrism(c(r), c(r), c(r), r() * 2, r() * 2),
  smin: (r) => smin(c(r), c(r), 0.05 + r()),
  polygon: (r) => sdPolygon(c(r), c(r), POLY_X, POLY_Y),
  lathe: (r) => sdLathe(c(r) / 2, c(r) / 2, c(r) / 2, PROFILE, r() * 0.1),
  planes: (r) => sdPlanes(c(r), c(r), c(r), PLANES),
};

const rows = (list: ReadonlyArray<readonly number[]>): string => list.map((c) => `${c[0]},${c[1]},${c[2]};`).join("");

function* framesOf(c: { width: number; height: number; colours: number; frames: number }, r: () => number) {
  const pixels = new Uint8Array(c.width * c.height);
  for (let k = 0; k < pixels.length; k += 1) pixels[k] = Math.floor(r() * c.colours);
  for (let f = 0; f < c.frames; f += 1) {
    if (r() > 0.3) {
      const x0 = Math.floor(r() * c.width), y0 = Math.floor(r() * c.height), bw = Math.floor(r() * 12), bh = Math.floor(r() * 12);
      for (let y = y0; y < c.height && y < y0 + bh; y += 1) for (let x = x0; x < c.width && x < x0 + bw; x += 1) pixels[y * c.width + x] = Math.floor(r() * c.colours);
    }
    yield { pixels: pixels.slice(), delay: 1 + Math.floor(r() * 6) };
  }
}

export const MATHS_OPS: Record<string, Op> = {
  "gif.encode": ([text]) => {
    const c = JSON.parse(sOf(text!)) as { width: number; height: number; colours: number; frames: number; seed: number; loop: number; once?: boolean }, r = drawer(c.seed);
    const palette = Array.from({ length: c.colours }, () => [Math.floor(r() * 256), Math.floor(r() * 256), Math.floor(r() * 256)]);
    const file = encodeGif({ width: c.width, height: c.height, palette, frames: framesOf(c, r), loop: c.loop, once: c.once ?? false });
    return [u(file.length), sha(file)];
  },
  "target.profile": ([id]) => { const p = targetProfile(sOf(id!) as never); return [s(p.id), s(p.label), s(p.kind), u(p.width), u(p.height), u(p.paletteLimit), u(p.channelBits), u(p.screen), d(p.dither), s(p.hardware ?? "")]; },
  "target.555": ([list]) => [s((JSON.parse(sOf(list!)) as number[][]).map((c) => { const w = rgb555(c), b = fromRgb555(w); return `${w}:${b[0]},${b[1]},${b[2]};`; }).join(""))],
  "target.reduce": ([list, limit]) => [s(rows(reduceColours(JSON.parse(sOf(list!)), uOf(limit!))))],
  "target.adapt": ([list, target]) => [s(rows(adaptTargetPalette(JSON.parse(sOf(list!)), sOf(target!) as never)))],
  "maths.noise": ([kind, seed, count]) => sweep(seed, count, NOISE[sOf(kind!)]!),
  "maths.sdf": ([kind, seed, count]) => sweep(seed, count, SDF[sOf(kind!)]!),
  "maths.host.ellipsoid": ([seed, count]) => sweep(seed, count, (r) => sdEllipsoid(c(r), c(r), c(r), 0.1 + r() * 2, 0.1 + r() * 2, 0.1 + r() * 2)),
  "maths.host.curl": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out = new Float64Array(uOf(count!) * 3);
    for (let i = 0; i < uOf(count!); i += 1) curlNoise(c(r), c(r), c(r), r() * 100, out, i * 3);
    return [sha(out)];
  },
  "maths.host.srgb": () => { const out = new Float64Array(256); for (let i = 0; i < 256; i += 1) out[i] = srgb8ToLinear(i); return [sha(out)]; },
  "maths.fnv": ([text]) => [u(fnv1a32(sOf(text!))), d(fnv1a32Signed(sOf(text!)))],
  "maths.tag": ([seed, tag]) => [u(seedTagHash(sOf(seed!), sOf(tag!)))],
  "maths.mulberry": ([seed, count]) => {
    const st = createMulberry32(uOf(seed!), true), out = new Float64Array(uOf(count!));
    for (let i = 0; i < out.length / 2; i += 1) out[i] = st();
    const kept = st.state();
    const a = st(), b = st();
    st.restore(kept);
    if (st() !== a || st() !== b) throw new Error("mulberry doesn't restore");
    for (let i = Math.floor(out.length / 2); i < out.length; i += 1) out[i] = st();
    return [u(kept), sha(out)];
  },
};
