// @keel-space/ships: ships and stations from a seed. One pass makes the picture, the
// named parts, the collision spheres, the hardpoints and the flight numbers, so what
// you see, what breaks, what you hit and how it flies all agree. Every part is a closed
// solid, so losing one shows the solid under it. Body axes are the flight's: +x right,
// +y up, -z forward. Same seed, same ship, to the bit: only arithmetic, square roots
// and the engine's exact cosine.

import { dcos } from "../../engine/dmath.ts";
import type { PartSpec } from "../../damage/src/index.ts";
import type { DamageModel } from "../../damage/src/index.ts";
import type { ShipSpec } from "../../flight/src/index.ts";

export type ShipRole = "fighter" | "gunship" | "freighter" | "station";
type P = [number, number, number];

/** Paint a vertex carries: which of the look's colours it wears. */
export const PAINT = { hull: 0, trim: 1, glass: 2, glow: 3, dark: 4 } as const;
type Paint = (typeof PAINT)[keyof typeof PAINT];

export type WeaponKind = "pulse" | "slug" | "turret";

export interface Hardpoint {
  /** The part that carries it: lose that, lose the gun. */
  readonly part: number;
  readonly at: P;
  readonly weapon: WeaponKind;
}

export interface Thruster { readonly part: number; readonly at: P; readonly radius: number }
export interface HitSphere { readonly part: number; readonly x: number; readonly y: number; readonly z: number; readonly r: number }

export interface ShipDesign {
  readonly seed: number;
  readonly role: ShipRole;
  readonly name: string;
  /** Also the damage model's parts. Parents come first. */
  readonly parts: readonly PartSpec[];
  readonly damage: DamageModel;
  readonly mesh: { readonly positions: Float32Array; readonly normals: Float32Array; readonly part: Float32Array; readonly paint: Float32Array };
  /** Spheres over the parts, for what hits it. */
  readonly spheres: readonly HitSphere[];
  /** Sphere round the whole thing, m. */
  readonly bound: number;
  readonly hardpoints: readonly Hardpoint[];
  readonly thrusters: readonly Thruster[];
  readonly spec: ShipSpec;
  /** kg. */
  readonly mass: number;
  readonly shield: { readonly capacity: number; readonly regen: number; readonly delay: number };
  /** Base, trim and engine colours, linear. */
  readonly colours: { readonly hull: P; readonly trim: P; readonly glow: P };
}

/** Parts a design may have: one row of the renderer's health texture. */
export const MAX_PARTS = 64;

const hash = (a: number, b: number): number => {
  let h = Math.imul(a ^ b, 0x9e3779b1);
  h ^= h >>> 15; h = Math.imul(h, 0x85ebca6b); h ^= h >>> 13; h = Math.imul(h, 0xc2b2ae35);
  return (h ^ (h >>> 16)) >>> 0;
};

function dice(seed: number): { f(): number; span(lo: number, hi: number): number; int(lo: number, hi: number): number; pick<T>(l: readonly T[]): T } {
  let n = 0;
  const f = (): number => hash(seed, (n += 1)) / 4294967296;
  return { f, span: (lo, hi) => lo + (hi - lo) * f(), int: (lo, hi) => lo + Math.floor(f() * (hi - lo + 1)), pick: (l) => l[Math.floor(f() * l.length)]! };
}

const dsin = (x: number): number => dcos(x - 1.5707963267948966);

interface Build {
  readonly tris: number[];
  readonly parts: PartSpec[];
  readonly bounds: { lo: P; hi: P }[];
  /** Flags per part: does it get hit spheres? (Inner parts don't.) */
  readonly solid: boolean[];
}

interface PartOptions { readonly role: string; readonly tough: number; readonly parent?: number; readonly hangs?: boolean; readonly vital?: boolean; readonly weight?: number; readonly inner?: boolean }

const newBuild = (): Build => ({ tris: [], parts: [], bounds: [], solid: [] });

/** Opens a part. Geometry goes to it through `skin`. */
function part(b: Build, id: string, o: PartOptions): number {
  const i = b.parts.length;
  if (i >= MAX_PARTS) throw new RangeError(`ships: more than ${MAX_PARTS} parts`);
  b.parts.push({ id, role: o.role, lo: [0, 0, 0], hi: [0, 0, 0], tough: o.tough, parent: o.parent ?? -1, hangs: o.hangs ?? false, vital: o.vital ?? false, weight: o.weight ?? 1 });
  b.bounds.push({ lo: [Infinity, Infinity, Infinity], hi: [-Infinity, -Infinity, -Infinity] });
  b.solid.push(!o.inner);
  return i;
}

const centreOf = (s: readonly P[]): P => { let x = 0, y = 0, z = 0; for (const p of s) { x += p[0]; y += p[1]; z += p[2]; } return [x / s.length, y / s.length, z / s.length]; };

function tri(b: Build, i: number, paint: Paint, inside: P, p: P, q: P, r: P): void {
  const ux = q[0] - p[0], uy = q[1] - p[1], uz = q[2] - p[2], vx = r[0] - p[0], vy = r[1] - p[1], vz = r[2] - p[2];
  let nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
  const l = Math.sqrt(nx * nx + ny * ny + nz * nz);
  if (l < 1e-9) return;
  nx /= l; ny /= l; nz /= l;
  // Wound outward, whichever way the sections ran: the solids are all convex enough.
  const cx = (p[0] + q[0] + r[0]) / 3 - inside[0], cy = (p[1] + q[1] + r[1]) / 3 - inside[1], cz = (p[2] + q[2] + r[2]) / 3 - inside[2];
  const flip = nx * cx + ny * cy + nz * cz < 0;
  if (flip) { nx = -nx; ny = -ny; nz = -nz; }
  const [a, c] = flip ? [r, p] : [p, r];
  for (const v of [a, q, c]) b.tris.push(v[0], v[1], v[2], nx, ny, nz, i, paint);
  const box = b.bounds[i]!;
  for (const v of [p, q, r]) for (let k = 0; k < 3; k += 1) { box.lo[k] = Math.min(box.lo[k]!, v[k]!); box.hi[k] = Math.max(box.hi[k]!, v[k]!); }
}

/** A closed solid through its sections, in order. Each section has the same number of points. */
function skin(b: Build, i: number, paint: Paint, sections: readonly (readonly P[])[]): void {
  const inside = centreOf(sections.map(centreOf));
  for (let s = 0; s + 1 < sections.length; s += 1) {
    const a = sections[s]!, c = sections[s + 1]!;
    for (let k = 0; k < a.length; k += 1) {
      const n = (k + 1) % a.length;
      tri(b, i, paint, inside, a[k]!, c[k]!, a[n]!);
      tri(b, i, paint, inside, a[n]!, c[k]!, c[n]!);
    }
  }
  for (const end of [sections[0]!, sections[sections.length - 1]!]) {
    const c = centreOf(end);
    for (let k = 0; k < end.length; k += 1) tri(b, i, paint, inside, c, end[k]!, end[(k + 1) % end.length]!);
  }
}

/** A ring round z. */
function ring(z: number, x: number, y: number, rx: number, ry: number, sides: number, turn = 0.5): P[] {
  const out: P[] = [];
  for (let k = 0; k < sides; k += 1) {
    const a = ((k + turn) / sides) * 6.283185307179586;
    out.push([x + dcos(a) * rx, y + dsin(a) * ry, z]);
  }
  return out;
}

/** A flat blade from root to tip, as diamonds: a wing, a fin, a panel. `up` lifts along y instead of out along x. */
function blade(rootX: number, tipX: number, rootY: number, tipY: number, rootZ: number, rootLen: number, tipZ: number, tipLen: number, thick: number): P[][] {
  const section = (x: number, y: number, z: number, l: number, t: number): P[] => [[x, y, z - l / 2], [x, y + t, z], [x, y, z + l / 2], [x, y - t, z]];
  return [section(rootX, rootY, rootZ, rootLen, thick), section(tipX, tipY, tipZ, tipLen, thick * 0.35)];
}

const mirror = (s: readonly (readonly P[])[]): P[][] => s.map((l) => l.map((p) => [-p[0], p[1], p[2]] as P));

/** Turns solids about z and moves them: how a station's ring is laid out. */
const placed = (s: readonly (readonly P[])[], angle: number, dx = 0, dy = 0): P[][] => {
  const c = dcos(angle), n = dsin(angle);
  return s.map((l) => l.map((p) => [p[0] * c - p[1] * n + dx, p[0] * n + p[1] * c + dy, p[2]] as P));
};

const NAMES_A = ["Kes", "Vor", "Ila", "Tal", "Ren", "Oro", "Sab", "Mir", "Dax", "Nyl", "Cor", "Hal"], NAMES_B = ["tra", "ven", "dor", "ix", "ara", "une", "eth", "ok", "ir", "ona"];
const CLASS: Record<ShipRole, string> = { fighter: "Lancer", gunship: "Bastion", freighter: "Hauler", station: "Station" };

const hsl = (h: number, s: number, l: number): P => {
  const k = (n: number): number => (n + h * 12) % 12, a = s * Math.min(l, 1 - l);
  const f = (n: number): number => l - a * Math.max(-1, Math.min(k(n) - 3, 9 - k(n), 1));
  return [f(0), f(8), f(4)];
};

/** Fills in each part's box from its triangles, and lays hit spheres along each. */
function finish(b: Build, seed: number, role: ShipRole, name: string, rest: Pick<ShipDesign, "hardpoints" | "thrusters" | "spec" | "mass" | "shield" | "colours">, damage: { reach: number; maxReach: number; reference: number }): ShipDesign {
  const parts = b.parts.map((p, i): PartSpec => ({ ...p, lo: b.bounds[i]!.lo, hi: b.bounds[i]!.hi }));
  const n = b.tris.length / 8, positions = new Float32Array(n * 3), normals = new Float32Array(n * 3), partOf = new Float32Array(n), paint = new Float32Array(n);
  for (let v = 0; v < n; v += 1) {
    const o = v * 8;
    positions[v * 3] = b.tris[o]!; positions[v * 3 + 1] = b.tris[o + 1]!; positions[v * 3 + 2] = b.tris[o + 2]!;
    normals[v * 3] = b.tris[o + 3]!; normals[v * 3 + 1] = b.tris[o + 4]!; normals[v * 3 + 2] = b.tris[o + 5]!;
    partOf[v] = b.tris[o + 6]!; paint[v] = b.tris[o + 7]!;
  }
  const spheres: HitSphere[] = [];
  let bound = 0;
  parts.forEach((p, i) => {
    for (const x of [p.lo, p.hi]) bound = Math.max(bound, Math.sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]));
    if (!b.solid[i]) return;
    const h: P = [(p.hi[0] - p.lo[0]) / 2, (p.hi[1] - p.lo[1]) / 2, (p.hi[2] - p.lo[2]) / 2];
    const axis = h[0] >= h[1] && h[0] >= h[2] ? 0 : h[1] >= h[2] ? 1 : 2, others = [0, 1, 2].filter((k) => k !== axis).map((k) => h[k]!).sort((u, v) => v - u);
    const r = Math.max(others[0]!, h[axis]! * 0.25), count = Math.min(5, Math.max(1, Math.ceil(h[axis]! / Math.max(0.5, r))));
    for (let k = 0; k < count; k += 1) {
      const c: P = [(p.lo[0] + p.hi[0]) / 2, (p.lo[1] + p.hi[1]) / 2, (p.lo[2] + p.hi[2]) / 2];
      c[axis] = p.lo[axis]! + (2 * h[axis]! * (k + 0.5)) / count;
      spheres.push({ part: i, x: c[0], y: c[1], z: c[2], r: Math.sqrt(r * r + (h[axis]! / count) ** 2 * 0.5) });
    }
  });
  return { seed, role, name, parts, damage: { parts, seed, ...damage }, mesh: { positions, normals, part: partOf, paint }, spheres, bound, ...rest };
}

const FLIGHT: Record<Exclude<ShipRole, "station">, Omit<ShipSpec, "clearance">> = {
  fighter: { forward: 90, reverse: 60, lateral: 55, vertical: 60, rate: [1.5, 1.0, 2.8], spin: [7, 4.5, 11], groundSpeed: 60, topSpeed: 460 },
  gunship: { forward: 42, reverse: 30, lateral: 24, vertical: 26, rate: [0.8, 0.55, 1.3], spin: [2.6, 1.8, 3.6], groundSpeed: 60, topSpeed: 320 },
  freighter: { forward: 20, reverse: 14, lateral: 10, vertical: 10, rate: [0.35, 0.25, 0.5], spin: [0.9, 0.7, 1.2], groundSpeed: 60, topSpeed: 240 },
};

/** A ship of a role, from a seed. */
export function generateShip(seed: number, role: Exclude<ShipRole, "station">): ShipDesign {
  const d = dice(hash(seed, role === "fighter" ? 1 : role === "gunship" ? 2 : 3)), b = newBuild();
  const big = role === "fighter" ? 1 : role === "gunship" ? 2.8 : 4.6;
  const length = d.span(15, 22) * big, wide = d.span(1.5, 2.1) * big * (role === "freighter" ? 1.5 : 1), tall = wide * d.span(0.62, 0.8);
  const sides = d.pick([6, 8, 8]), wingSpan = (role === "freighter" ? d.span(0.5, 0.8) : d.span(2.4, 3.8)) * wide, sweep = d.span(0.2, 0.9);
  const nacelles = role === "fighter" ? d.pick([0, 2, 2]) : 2, fins = d.int(1, 2), tough = (role === "fighter" ? 5200 : role === "gunship" ? 26_000 : 42_000);
  const fore = -length * 0.5, mid = -length * 0.08, aft = length * 0.28, tail = length * 0.5;
  const nose = ring(fore, 0, -tall * 0.1, wide * 0.1, tall * 0.1, sides), r1 = ring(mid, 0, 0, wide * 0.8, tall * 0.8, sides), r2 = ring(aft, 0, 0.05 * tall, wide, tall, sides), r3 = ring(tail, 0, 0, wide * 0.72, tall * 0.72, sides);

  const hullAft = part(b, "hull.aft", { role: "hull", tough: tough * 1.1, weight: 5 });
  skin(b, hullAft, PAINT.hull, [r2, r3]);
  const hullMid = part(b, "hull.mid", { role: "hull", tough: tough * 1.2, parent: hullAft, weight: 6 });
  skin(b, hullMid, PAINT.hull, [r1, r2]);
  const hullFore = part(b, "hull.fore", { role: "hull", tough: tough * 0.7, parent: hullMid, hangs: true, weight: 3 });
  skin(b, hullFore, PAINT.trim, [nose, ring(fore * 0.55, 0, -tall * 0.05, wide * 0.42, tall * 0.42, sides), r1]);
  const bridge = part(b, "bridge", { role: "bridge", tough: tough * 0.35, parent: hullMid, hangs: true, weight: 1 });
  skin(b, bridge, PAINT.glass, [ring(mid - length * 0.17, 0, tall * 0.55, wide * 0.1, tall * 0.1, 6), ring(mid - length * 0.03, 0, tall * 0.82, wide * 0.42, tall * 0.34, 6), ring(mid + length * 0.1, 0, tall * 0.78, wide * 0.2, tall * 0.1, 6)]);
  // What a torn hull shows: the reactor kills the ship, and the shield generator holds the shields up.
  const reactor = part(b, "reactor", { role: "reactor", tough: tough * 1.6, parent: hullAft, vital: true, weight: 4, inner: true });
  skin(b, reactor, PAINT.dark, [ring(aft - length * 0.12, 0, 0, wide * 0.5, tall * 0.5, 6), ring(aft, 0, 0, wide * 0.55, tall * 0.55, 6), ring(aft + length * 0.1, 0, 0, wide * 0.5, tall * 0.5, 6)]);
  const shieldPart = part(b, "shield", { role: "shield", tough: tough * 0.7, parent: hullMid, weight: 1, inner: true });
  skin(b, shieldPart, PAINT.dark, [ring(mid + length * 0.02, 0, 0, wide * 0.45, tall * 0.45, 6), ring(mid + length * 0.14, 0, 0, wide * 0.45, tall * 0.45, 6)]);

  const hardpoints: Hardpoint[] = [], thrusters: Thruster[] = [];
  for (const [side, s] of [["R", 1], ["L", -1]] as const) {
    const wing = part(b, `wing.${side}`, { role: "wing", tough: tough * 0.6, parent: hullMid, hangs: true, weight: 2 });
    const y = -tall * 0.2, tipZ = aft + (tail - aft) * sweep * 0.5, tipY = y + wingSpan * d.span(-0.05, 0.12), solids = blade(wide * 0.6, wide + wingSpan, y, tipY, length * 0.1, length * 0.46, tipZ, length * 0.14, tall * 0.2);
    skin(b, wing, PAINT.hull, s > 0 ? solids : mirror(solids));
    const gun = part(b, `gun.${side}`, { role: "weapon", tough: tough * 0.25, parent: wing, weight: 0.5 });
    const gx = (wide + wingSpan * 0.55) * s, gy = (y + tipY) * 0.5 - tall * 0.05, gz = length * 0.02;
    skin(b, gun, PAINT.dark, [ring(gz - length * 0.14, gx, gy, big * 0.13, big * 0.13, 5), ring(gz + length * 0.06, gx, gy, big * 0.22, big * 0.22, 5)]);
    hardpoints.push({ part: gun, at: [gx, gy, gz - length * 0.14], weapon: role === "freighter" ? "turret" : d.f() < 0.75 ? "pulse" : "slug" });
    if (nacelles) {
      const nx = (wide + wingSpan * 0.18) * s, ny = y + tall * 0.1, nl = length * 0.34, rn = wide * 0.34, z0 = aft - nl * 0.4;
      const nac = part(b, `nacelle.${side}`, { role: "engine", tough: tough * 0.5, parent: wing, hangs: true, weight: 1.5 });
      skin(b, nac, PAINT.trim, [ring(z0 - nl * 0.5, nx, ny, rn * 0.4, rn * 0.4, 6), ring(z0, nx, ny, rn, rn, 6), ring(z0 + nl * 0.5, nx, ny, rn * 0.8, rn * 0.8, 6)]);
      const eng = part(b, `engine.${side}`, { role: "engine", tough: tough * 0.25, parent: nac, weight: 0.5 });
      skin(b, eng, PAINT.glow, [ring(z0 + nl * 0.5, nx, ny, rn * 0.7, rn * 0.7, 6), ring(z0 + nl * 0.54, nx, ny, rn * 0.62, rn * 0.62, 6)]);
      thrusters.push({ part: eng, at: [nx, ny, z0 + nl * 0.54], radius: rn * 0.7 });
    }
  }
  if (!nacelles) {
    const eng = part(b, "engine.main", { role: "engine", tough: tough * 0.4, parent: hullAft, weight: 1 });
    skin(b, eng, PAINT.glow, [ring(tail, 0, 0, wide * 0.55, tall * 0.55, sides), ring(tail + 0.3, 0, 0, wide * 0.5, tall * 0.5, sides)]);
    thrusters.push({ part: eng, at: [0, 0, tail + 0.3], radius: wide * 0.55 });
  }
  for (let k = 0; k < fins; k += 1) {
    const x = fins === 1 ? 0 : (k ? -1 : 1) * wide * 0.5, thick = wide * 0.05;
    // Upright, so its thickness is across x: a diamond at the root and a smaller one at the tip.
    const section = (y: number, z: number, l: number, t: number): P[] => [[x, y, z - l / 2], [x + t, y, z], [x, y, z + l / 2], [x - t, y, z]];
    const fin = part(b, fins === 1 ? "fin" : `fin.${k ? "L" : "R"}`, { role: "hull", tough: tough * 0.25, parent: hullAft, hangs: true, weight: 0.5 });
    skin(b, fin, PAINT.trim, [section(tall * 0.6, aft + (tail - aft) * 0.3, length * 0.26, thick), section(tall * 2 + wide * 0.4, tail, length * 0.1, thick * 0.35)]);
  }
  if (role !== "fighter") {
    const count = role === "gunship" ? d.int(2, 4) : 2;
    for (let k = 0; k < count; k += 1) {
      const z = mid + ((k + 0.5) / count) * (aft - mid), top = k % 2 === 0, y = (top ? 1 : -1) * tall * 0.95;
      const t = part(b, `turret.${k}`, { role: "weapon", tough: tough * 0.2, parent: top ? hullMid : hullAft, weight: 0.5 });
      skin(b, t, PAINT.dark, [ring(z - big * 0.5, 0, y, big * 0.4, big * 0.3, 6), ring(z, 0, y * 1.1, big * 0.5, big * 0.35, 6), ring(z + big * 0.5, 0, y, big * 0.4, big * 0.3, 6)]);
      hardpoints.push({ part: t, at: [0, y * 1.2, z], weapon: "turret" });
    }
  }
  if (role === "freighter") {
    for (let k = 0; k < 4; k += 1) {
      const s = k % 2 ? -1 : 1, z = mid + (k >> 1) * length * 0.26, x = (wide + wide * 0.62) * s, r = wide * 0.62;
      const pod = part(b, `cargo.${k}`, { role: "cargo", tough: tough * 0.5, parent: hullMid, hangs: true, weight: 2 });
      skin(b, pod, PAINT.trim, [ring(z - length * 0.11, x, 0, r * 0.7, r * 0.7, 8), ring(z - length * 0.08, x, 0, r, r, 8), ring(z + length * 0.08, x, 0, r, r, 8), ring(z + length * 0.11, x, 0, r * 0.7, r * 0.7, 8)]);
    }
  }
  const hue = d.f(), hull = hsl(hue, d.span(0.06, 0.2), d.span(0.32, 0.5)), trim = hsl((hue + d.span(0.3, 0.6)) % 1, d.span(0.35, 0.6), d.span(0.28, 0.42)), glow = hsl(d.pick([0.55, 0.58, 0.08, 0.95]), 0.85, 0.62);
  const mass = role === "fighter" ? length * 1200 : role === "gunship" ? length * 5200 : length * 9000;
  const name = `${d.pick(NAMES_A)}${d.pick(NAMES_B)} ${CLASS[role]}`;
  const capacity = role === "fighter" ? 5000 : role === "gunship" ? 20_000 : 14_000;
  return finish(b, seed, role, name, {
    hardpoints, thrusters, mass, colours: { hull, trim, glow },
    spec: { ...FLIGHT[role], clearance: length * 0.4 },
    shield: { capacity, regen: capacity * 0.035, delay: 6 },
  }, { reach: big * 2.2, maxReach: big * 7, reference: 1000 });
}

/** A station: a hub with a dock at -z, a ring on spokes, panels and point defence. Bigger than anything that attacks it. */
export function generateStation(seed: number): ShipDesign {
  const d = dice(hash(seed, 4)), b = newBuild();
  const R = d.span(300, 360), tube = d.span(30, 42), hubR = d.span(55, 75), hubL = d.span(230, 300), segments = 12, spokes = d.pick([3, 4]), tough = 1_200_000;
  const hub = part(b, "hub", { role: "hull", tough: tough * 4, weight: 8 });
  skin(b, hub, PAINT.hull, [ring(-hubL * 0.28, 0, 0, hubR * 0.95, hubR * 0.95, 12), ring(hubL * 0.1, 0, 0, hubR, hubR, 12), ring(hubL * 0.42, 0, 0, hubR * 0.7, hubR * 0.7, 12), ring(hubL * 0.5, 0, 0, hubR * 0.3, hubR * 0.3, 12)]);
  const dock = part(b, "dock", { role: "dock", tough: tough * 2, parent: hub, weight: 2 });
  skin(b, dock, PAINT.trim, [ring(-hubL * 0.5, 0, 0, hubR * 0.62, hubR * 0.32, 8), ring(-hubL * 0.42, 0, 0, hubR * 0.9, hubR * 0.6, 8), ring(-hubL * 0.28, 0, 0, hubR * 0.95, hubR * 0.95, 8)]);
  const light = part(b, "dock.lights", { role: "dock", tough: tough * 0.2, parent: dock, weight: 0.1 });
  skin(b, light, PAINT.glow, [ring(-hubL * 0.505, 0, 0, hubR * 0.5, hubR * 0.22, 8), ring(-hubL * 0.5, 0, 0, hubR * 0.46, hubR * 0.2, 8)]);
  const spokeParts: number[] = [];
  for (let k = 0; k < spokes; k += 1) {
    const a = (k / spokes) * 6.283185307179586 + 0.4, p = part(b, `spoke.${k}`, { role: "structure", tough: tough * 1.2, parent: hub, weight: 2 });
    skin(b, p, PAINT.trim, placed([[[hubR, -9, -14], [hubR, 9, -14], [hubR, 9, 14], [hubR, -9, 14]], [[R, -7, -11], [R, 7, -11], [R, 7, 11], [R, -7, 11]]], a));
    spokeParts.push(p);
  }
  for (let k = 0; k < segments; k += 1) {
    const a0 = (k / segments) * 6.283185307179586, a1 = ((k + 1) / segments) * 6.283185307179586;
    const p = part(b, `ring.${k}`, { role: "hull", tough: tough * 1.6, parent: spokeParts[k % spokes]!, hangs: true, weight: 3 });
    const at = (a: number): P[] => { const c = dcos(a), s = dsin(a); return [0, 1, 2, 3, 4, 5, 6, 7].map((n) => { const t = ((n + 0.5) / 8) * 6.283185307179586, r = R + dcos(t) * tube, z = dsin(t) * tube * 1.4; return [c * r, s * r, z] as P; }); };
    skin(b, p, k % 3 === 0 ? PAINT.trim : PAINT.hull, [at(a0), at((a0 + a1) / 2), at(a1)]);
  }
  for (let k = 0; k < 4; k += 1) {
    const a = (k / 4) * 6.283185307179586 + 0.78, p = part(b, `panel.${k}`, { role: "panel", tough: tough * 0.3, parent: hub, hangs: true, weight: 1 });
    const slab = (x: number, z: number): P[] => [[x, -60, z], [x, 60, z], [x, 60, z + 3], [x, -60, z + 3]];
    skin(b, p, PAINT.glass, placed([slab(hubR, hubL * 0.26), slab(hubR + 150, hubL * 0.3)], a));
  }
  const hardpoints: Hardpoint[] = [];
  for (let k = 0; k < 6; k += 1) {
    const a = (k / 6) * 6.283185307179586 + 0.2, c = dcos(a), s = dsin(a), x = c * (R + tube), y = s * (R + tube), p = part(b, `turret.${k}`, { role: "weapon", tough: tough * 0.08, parent: hub, weight: 0.3 });
    skin(b, p, PAINT.dark, [ring(-12, x, y, 9, 9, 6), ring(0, x, y, 12, 12, 6), ring(12, x, y, 9, 9, 6)]);
    hardpoints.push({ part: p, at: [x * 1.04, y * 1.04, 0], weapon: "turret" });
  }
  const hue = d.f();
  return finish(b, seed, "station", `${d.pick(NAMES_A)}${d.pick(NAMES_B)} Station`, {
    hardpoints, thrusters: [], mass: 8e9, colours: { hull: hsl(hue, 0.05, 0.52), trim: hsl((hue + 0.5) % 1, 0.3, 0.34), glow: [0.6, 0.85, 1] },
    spec: { ...FLIGHT.freighter, clearance: 0 },
    shield: { capacity: 600_000, regen: 30_000, delay: 8 },
  }, { reach: 40, maxReach: 120, reference: 1000 });
}
