// The TypeScript side of every public op: what native/keel/test/vectors/core_ops.cpp is held to.
// Tokens are typed text (format: ../README.md), so a case is compared as strings on every host.

import { createHash } from "node:crypto";
import { DMATH, createRoll, deriveSeed, dcbrt, dhypot, normalizeSeed, oklch, rampColours, seedFromToken, stream } from "../../packages/core/src/index.ts";
import type { RoleLook } from "../../packages/core/src/index.ts";
import { canonicalJson } from "../../packages/replay/src/run.ts";

export type Tokens = string[];
export type Op = (input: Tokens) => Tokens;

export function d(x: number): string {
  if (Number.isNaN(x)) return "d:nan";
  const b = Buffer.alloc(8);
  b.writeDoubleBE(x);
  return `d:${b.toString("hex")}`;
}
export function dOf(token: string): number {
  return token === "d:nan" ? Number.NaN : Buffer.from(token.slice(2), "hex").readDoubleBE();
}
export const u = (x: number | bigint): string => `u:${x}`;
export const uOf = (token: string): number => Number(token.slice(2));
export const s = (text: string): string =>
  `s:${[...Buffer.from(text, "utf8")].map((b) => (/[A-Za-z0-9\-_.:]/.test(String.fromCharCode(b)) ? String.fromCharCode(b) : `%${b.toString(16).toUpperCase().padStart(2, "0")}`)).join("")}`;
export const sOf = (token: string): string => Buffer.from(token.slice(2).replace(/%([0-9A-F]{2})/g, (_, h: string) => String.fromCharCode(Number.parseInt(h, 16))), "latin1").toString("utf8");

/** The sweeps' inputs: a 32-bit xorshift, each draw u turned into u / 2^32. */
function draws(seed: number, n: number): Float64Array {
  const out = new Float64Array(n);
  let x = seed >>> 0;
  for (let i = 0; i < n; i += 1) {
    x ^= x << 13; x >>>= 0;
    x ^= x >>> 17;
    x ^= x << 5; x >>>= 0;
    out[i] = x / 4294967296;
  }
  return out;
}

const SWEEP: Record<string, (a: number, b: number) => number> = {
  sin: (a) => Math.sin(a), cos: (a) => Math.cos(a), exp: (a) => Math.exp(a), pow: (a, b) => Math.pow(a, b),
  pow22: (a) => Math.pow(a, 22), "pow0.75": (a) => Math.pow(a, 0.75), "pow-round": (a, b) => Math.pow(a, Math.round(b)), atan2: (a, b) => Math.atan2(a, b),
};

function jsSweep([fn, seed, count, lo, hi, lo2, hi2]: Tokens): Tokens {
  const f = SWEEP[sOf(fn!)]!, n = uOf(count!), a0 = dOf(lo!), a1 = dOf(hi!), b0 = dOf(lo2!), b1 = dOf(hi2!), two = b0 !== b1;
  const raw = draws(uOf(seed!), two ? n * 2 : n), out = new Float64Array(n);
  for (let i = 0; i < n; i += 1) {
    out[i] = f(a0 + raw[two ? i * 2 : i]! * (a1 - a0), two ? b0 + raw[i * 2 + 1]! * (b1 - b0) : 0);
  }
  return [s(createHash("sha256").update(Buffer.from(out.buffer)).digest("hex"))];
}

const unary = (f: (x: number) => number): Op => ([x]) => [d(f(dOf(x!)))];
const binary = (f: (x: number, y: number) => number): Op => ([x, y]) => [d(f(dOf(x!), dOf(y!)))];
const FLAT = { kind: "none" as const, freq: 1, angle: 0, width: 1, shift: 0, ink: null };

function streamValues(input: Tokens, draw: (st: ReturnType<typeof stream>) => number): Tokens {
  const st = stream(createRoll(sOf(input[0]!)), uOf(input[1]!));
  return Array.from({ length: uOf(input[2]!) }, () => d(draw(st)));
}

export const OPS: Record<string, Op> = {
  ...Object.fromEntries((["sin", "cos", "tan", "atan", "exp", "log", "log10", "log2", "asin", "acos"] as const).map((name) => [`dmath.${name}`, unary(DMATH[name])])),
  "dmath.cbrt": unary(dcbrt),
  "dmath.atan2": binary(DMATH.atan2),
  "dmath.pow": binary(DMATH.pow),
  "dmath.hypot": (input) => [d(dhypot(...(input.map(dOf) as [number, number])))],
  "js.sin": unary(Math.sin), "js.cos": unary(Math.cos), "js.exp": unary(Math.exp),
  "js.pow": binary(Math.pow), "js.atan2": binary(Math.atan2),
  "js.sweep": jsSweep,
  "rng.normalize": ([v]) => [s(normalizeSeed(sOf(v!)))],
  "rng.token": ([t, c]) => [s(seedFromToken(uOf(t!), sOf(c!)))],
  "rng.at": ([seed, slot]) => [u(createRoll(sOf(seed!)).at(uOf(slot!)))],
  "rng.sub": ([seed, slot, n]) => {
    const sub = createRoll(sOf(seed!)).sub(uOf(slot!));
    return Array.from({ length: uOf(n!) }, () => u(sub.next()));
  },
  "rng.stream": (input) => streamValues(input, (st) => st.f()),
  "rng.between": (input) => streamValues(input, (st) => st.between(dOf(input[3]!), dOf(input[4]!))),
  "rng.derive": ([seed, label]) => [s(deriveSeed(sOf(seed!), sOf(label!)))],
  "rng.derive_n": ([seed, label]) => [s(deriveSeed(sOf(seed!), uOf(label!)))],
  "colour.oklch": ([l, c, h]) => oklch(dOf(l!), dOf(c!), dOf(h!)).map(u),
  "colour.ramp": ([hue, chroma, light, span, finish, len]) => {
    const look = { hue: dOf(hue!), chroma: dOf(chroma!), light: dOf(light!), span: dOf(span!), finish: sOf(finish!) as RoleLook["finish"], pattern: FLAT };
    return rampColours(look as RoleLook, uOf(len!)).flat().map(u);
  },
  sha256: ([text]) => [s(createHash("sha256").update(sOf(text!), "utf8").digest("hex"))],
  "json.canonical": ([text]) => [s(canonicalJson(JSON.parse(sOf(text!))))],
};

/** Ops the JavaScript host computes differently off Apple silicon, on purpose: see ../README.md. */
export const ARM64_ONLY = /^js\./;
