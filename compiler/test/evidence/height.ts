// A pinned copy of packages/planet/src/height.ts from the space game, so the evidence runs the real code.
// The planet's height: plain 3D fbm of gradient noise over the sphere, so it has
// no seams or poles. Built only from + - * / floor and integer hashing, which IEEE
// 754 and ECMAScript define exactly, so every engine computes the same bits and
// gameplay has one authoritative height. No sin, pow or table built with them.

import type { Body, Flat } from "./key.ts";

/** Octaves: wavelengths 2^22 m (4,194 km) down to 2^-2 m (25 cm). */
export const OCTAVES = 25;

const amps = new Float64Array(OCTAVES), freqs = new Float64Array(OCTAVES);
{
  let a = 3200, f = 1 / 4194304;
  for (let i = 0; i < OCTAVES; i += 1) {
    amps[i] = a; freqs[i] = f;
    // (Rough down to a kilometre or so, then the steeper spectrum real ground has.)
    a *= i < 12 ? 0.7 : 0.52;
    f *= 2;
  }
}

/** No height can pass this in either direction: gradient noise here stays inside +-1. */
export const HEIGHT_BOUND = amps.reduce((s, a) => s + a, 0);

/** Roughly how far height strays within a patch `size` metres across, for bounds before it has been generated. */
export function heightSpread(size: number): number {
  let s = 0;
  for (let i = 0; i < OCTAVES; i += 1) s += amps[i]! * Math.min(1, 3 * size * freqs[i]!);
  return s;
}

const hash = (x: number, y: number, z: number, seed: number): number => {
  let h = Math.imul(x, 0x8da6b343) ^ Math.imul(y, 0xd8163841) ^ Math.imul(z, 0xcb1ab31f) ^ seed;
  h = Math.imul(h ^ (h >>> 15), 0x2c1b3c6d);
  h = Math.imul(h ^ (h >>> 12), 0x297a2d39);
  return h ^ (h >>> 15);
};

// The dot of a corner's offset with one of the 12 cube-edge gradients.
const grad = (h: number, x: number, y: number, z: number): number => {
  const k = h & 15;
  const u = k < 8 ? x : y;
  const v = k < 4 ? y : k === 12 || k === 14 ? x : z;
  return (k & 1 ? -u : u) + (k & 2 ? -v : v);
};

/** Gradient noise in about [-1, 1]. */
export function noise(x: number, y: number, z: number, seed: number): number {
  const fx = Math.floor(x), fy = Math.floor(y), fz = Math.floor(z);
  const dx = x - fx, dy = y - fy, dz = z - fz;
  const ix = fx | 0, iy = fy | 0, iz = fz | 0;
  const u = dx * dx * dx * (dx * (dx * 6 - 15) + 10);
  const v = dy * dy * dy * (dy * (dy * 6 - 15) + 10);
  const w = dz * dz * dz * (dz * (dz * 6 - 15) + 10);
  const a0 = grad(hash(ix, iy, iz, seed), dx, dy, dz);
  const a1 = grad(hash(ix + 1, iy, iz, seed), dx - 1, dy, dz);
  const b0 = grad(hash(ix, iy + 1, iz, seed), dx, dy - 1, dz);
  const b1 = grad(hash(ix + 1, iy + 1, iz, seed), dx - 1, dy - 1, dz);
  const c0 = grad(hash(ix, iy, iz + 1, seed), dx, dy, dz - 1);
  const c1 = grad(hash(ix + 1, iy, iz + 1, seed), dx - 1, dy, dz - 1);
  const d0 = grad(hash(ix, iy + 1, iz + 1, seed), dx, dy - 1, dz - 1);
  const d1 = grad(hash(ix + 1, iy + 1, iz + 1, seed), dx - 1, dy - 1, dz - 1);
  const a = a0 + u * (a1 - a0), b = b0 + u * (b1 - b0), c = c0 + u * (c1 - c0), d = d0 + u * (d1 - d0);
  const e = a + v * (b - a), f = c + v * (d - c);
  return e + w * (f - e);
}

/** Height above the radius (m) at a unit direction: the exact authority gameplay stands on. */
export function heightAt(x: number, y: number, z: number, radius: number, seed: number): number {
  const px = x * radius, py = y * radius, pz = z * radius;
  let h = 0, s = seed | 0;
  for (let i = 0; i < OCTAVES; i += 1) {
    const f = freqs[i]!;
    h += amps[i]! * noise(px * f + 0.5, py * f + 0.5, pz * f + 0.5, s);
    s = (s + 0x9e3779b9) | 0;
  }
  return h;
}

/** A height as a settlement left it: level inside, the land's own past the ring, and a smooth ramp between. Only + - * /, like the rest. */
export function levelled(h: number, x: number, y: number, z: number, radius: number, flat: Flat): number {
  const dx = x - flat.x, dy = y - flat.y, dz = z - flat.z, d = Math.sqrt(dx * dx + dy * dy + dz * dz) * radius;
  if (d >= flat.outer) return h;
  if (d <= flat.inner) return flat.height;
  const t = (flat.outer - d) / (flat.outer - flat.inner);
  return h + (flat.height - h) * (t * t * (3 - 2 * t));
}

/** The ground of a world at a unit direction (m above the sea, below it where it's sea bed): the authority, settlements included. */
export function groundAt(x: number, y: number, z: number, body: Body): number {
  const h = heightAt(x, y, z, body.radius, body.seed);
  return body.flat ? levelled(h, x, y, z, body.radius, body.flat) : h;
}

/** The top of what's there, ground or sea (m above the sea): what a ship stands on. */
export const surfaceAt = (x: number, y: number, z: number, body: Body): number => { const h = groundAt(x, y, z, body); return body.dry || h > 0 ? h : 0; };

/** Octaves a grid of this cell size (m) can show: anything finer than a cell only aliases. The deepest levels get all of them. */
export function octavesFor(cell: number): number {
  for (let i = OCTAVES - 1; i > 0; i -= 1) if (freqs[i]! * cell <= 1) return i + 1;
  return 1;
}

/** The most a height with only the first `octaves` can stray from the exact one (m). */
export function droppedAmplitude(octaves: number): number {
  let s = 0;
  for (let i = octaves; i < OCTAVES; i += 1) s += amps[i]!;
  return s;
}

// The last lattice cell each octave saw, with its 8 corner hashes: neighbouring samples of a low octave share one.
const cellX = new Int32Array(OCTAVES), cellY = new Int32Array(OCTAVES), cellZ = new Int32Array(OCTAVES), cellSeed = new Int32Array(OCTAVES);
const known = new Uint8Array(OCTAVES), corners = new Int32Array(OCTAVES * 8);

/** One octave's noise: the same bits as `noise`, keeping its lattice hashes from the last sample. */
function octaveNoise(o: number, x: number, y: number, z: number, seed: number): number {
  const fx = Math.floor(x), fy = Math.floor(y), fz = Math.floor(z);
  const dx = x - fx, dy = y - fy, dz = z - fz;
  const ix = fx | 0, iy = fy | 0, iz = fz | 0, c = o * 8;
  if (!known[o] || cellX[o] !== ix || cellY[o] !== iy || cellZ[o] !== iz || cellSeed[o] !== seed) {
    known[o] = 1; cellX[o] = ix; cellY[o] = iy; cellZ[o] = iz; cellSeed[o] = seed;
    corners[c] = hash(ix, iy, iz, seed); corners[c + 1] = hash(ix + 1, iy, iz, seed);
    corners[c + 2] = hash(ix, iy + 1, iz, seed); corners[c + 3] = hash(ix + 1, iy + 1, iz, seed);
    corners[c + 4] = hash(ix, iy, iz + 1, seed); corners[c + 5] = hash(ix + 1, iy, iz + 1, seed);
    corners[c + 6] = hash(ix, iy + 1, iz + 1, seed); corners[c + 7] = hash(ix + 1, iy + 1, iz + 1, seed);
  }
  const u = dx * dx * dx * (dx * (dx * 6 - 15) + 10);
  const v = dy * dy * dy * (dy * (dy * 6 - 15) + 10);
  const w = dz * dz * dz * (dz * (dz * 6 - 15) + 10);
  const a0 = grad(corners[c]!, dx, dy, dz), a1 = grad(corners[c + 1]!, dx - 1, dy, dz);
  const b0 = grad(corners[c + 2]!, dx, dy - 1, dz), b1 = grad(corners[c + 3]!, dx - 1, dy - 1, dz);
  const c0 = grad(corners[c + 4]!, dx, dy, dz - 1), c1 = grad(corners[c + 5]!, dx - 1, dy, dz - 1);
  const d0 = grad(corners[c + 6]!, dx, dy - 1, dz - 1), d1 = grad(corners[c + 7]!, dx - 1, dy - 1, dz - 1);
  const a = a0 + u * (a1 - a0), b = b0 + u * (b1 - b0), e = c0 + u * (c1 - c0), g = d0 + u * (d1 - d0);
  const m = a + v * (b - a), n = e + v * (g - e);
  return m + w * (n - m);
}

/** Heights for a run of unit directions (x, y, z triples), from the first `octaves`: what a patch shows. With all of them, `heightAt` to the bit. */
export function displayHeights(unit: Float64Array, out: Float64Array, count: number, radius: number, seed: number, octaves: number): void {
  out.fill(0, 0, count);
  let s = seed | 0;
  for (let i = 0; i < octaves; i += 1) {
    const f = freqs[i]!, a = amps[i]!;
    for (let k = 0, p = 0; k < count; k += 1, p += 3) {
      out[k] = out[k]! + a * octaveNoise(i, unit[p]! * radius * f + 0.5, unit[p + 1]! * radius * f + 0.5, unit[p + 2]! * radius * f + 0.5, s);
    }
    s = (s + 0x9e3779b9) | 0;
  }
}
