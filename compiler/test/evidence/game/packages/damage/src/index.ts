// @keel-space/damage: damage to anything made of named parts. A generic rewrite of the
// ideas in REDLINE's car model, which stays as it is: one stream of impacts with one
// writer and many readers, a blow's reach falling off with distance to a part's box,
// parts that go on, hanging, off, and the same impacts in the same order making the
// same damage. Nothing here knows what a ship is. The parts are data, and any number
// of them can hang in a tree, so losing a wing loses what's bolted to it.
//
//   const state = createDamage(model);
//   applyHit(model, state, energy, x, y, z, listener);   // a point in the thing's own axes
//
// No clock and no Math.random: only arithmetic and square roots, so a server can run it.

export type Point = readonly [number, number, number];

export interface PartSpec {
  /** Unique within the model: "wing.L". */
  readonly id: string;
  /** What it does for its owner, for whoever reads the damage. The model doesn't care. */
  readonly role: string;
  readonly lo: Point;
  readonly hi: Point;
  /** Joules that wear it from whole to gone. */
  readonly tough: number;
  /** The part it hangs from, or -1. Off goes down the tree. */
  readonly parent: number;
  /** Shows a part hanging before it goes. */
  readonly hangs: boolean;
  /** Losing it ends the whole thing. */
  readonly vital: boolean;
  /** Its share of the integrity meter. */
  readonly weight: number;
}

export interface DamageModel {
  readonly parts: readonly PartSpec[];
  /** Seeds the per-blow variation, so two of a kind wear differently and a replay stays exact. */
  readonly seed: number;
  /** Metres a blow of `reference` joules reaches, and the most any blow does. */
  readonly reach: number;
  readonly maxReach: number;
  readonly reference: number;
}

export const ON = 0, HANGING = 1, OFF = 2;
/** Health at which a part that hangs starts hanging. */
export const HANG = 0.45;

export interface DamageState {
  /** Per part, 0..1. */
  readonly health: Float64Array;
  /** Per part: ON, HANGING, OFF. */
  readonly state: Uint8Array;
  /** Counts every change, so a reader can tell when to look. */
  version: number;
  /** Blows taken: the variation's counter. */
  blows: number;
  dead: boolean;
}

/** Told of a part changing state, in the order it happened. */
export type DamageListener = (kind: "hang" | "detach" | "dead", part: number) => void;

export const createDamage = (model: DamageModel): DamageState => ({ health: new Float64Array(model.parts.length).fill(1), state: new Uint8Array(model.parts.length), version: 0, blows: 0, dead: false });

export function repair(state: DamageState): void {
  state.health.fill(1); state.state.fill(ON); state.dead = false; state.version += 1;
}

const mix = (a: number, b: number): number => {
  let h = Math.imul(a ^ b, 0x9e3779b1);
  h ^= h >>> 15; h = Math.imul(h, 0x85ebca6b); h ^= h >>> 13; h = Math.imul(h, 0xc2b2ae35);
  return (h ^ (h >>> 16)) >>> 0;
};

/** Metres from a point to a box, 0 inside it. */
export function distanceTo(p: PartSpec, x: number, y: number, z: number): number {
  const dx = Math.max(p.lo[0] - x, 0, x - p.hi[0]), dy = Math.max(p.lo[1] - y, 0, y - p.hi[1]), dz = Math.max(p.lo[2] - z, 0, z - p.hi[2]);
  return Math.sqrt(dx * dx + dy * dy + dz * dz);
}

export const reachOf = (m: DamageModel, energy: number): number => Math.min(m.maxReach, m.reach * Math.sqrt(energy / m.reference));

const detach = (m: DamageModel, s: DamageState, part: number, on: DamageListener | null): void => {
  if (s.state[part] === OFF) return;
  s.state[part] = OFF;
  s.health[part] = 0;
  on?.("detach", part);
  if (m.parts[part]!.vital && !s.dead) { s.dead = true; on?.("dead", part); }
  // (Parts come after their parents, so one pass sees the whole branch.)
  for (let i = part + 1; i < m.parts.length; i += 1) if (m.parts[i]!.parent === part) detach(m, s, i, on);
};

/** One blow of `energy` joules at a point in the model's own axes. Everything in reach takes its share by distance. */
export function applyHit(m: DamageModel, s: DamageState, energy: number, x: number, y: number, z: number, on: DamageListener | null = null): void {
  if (!(energy > 0) || s.dead) return;
  const R = reachOf(m, energy), blow = (s.blows += 1);
  for (let i = 0; i < m.parts.length; i += 1) {
    if (s.state[i] === OFF) continue;
    const p = m.parts[i]!, d = distanceTo(p, x, y, z);
    if (d >= R) continue;
    const k = 1 - d / R, roll = mix(mix(m.seed, blow), i) / 4294967296;
    // (k^1.5 by square root, which every engine rounds alike.)
    s.health[i] = Math.max(0, s.health[i]! - (energy * k * Math.sqrt(k) * (0.75 + roll * 0.5)) / p.tough);
    if (s.health[i]! <= 0) detach(m, s, i, on);
    else if (s.state[i] === ON && p.hangs && s.health[i]! < HANG) { s.state[i] = HANGING; on?.("hang", i); }
  }
  s.version += 1;
}

/** What's left, 0..1, by weight. */
export function integrity(m: DamageModel, s: DamageState): number {
  let have = 0, all = 0;
  for (let i = 0; i < m.parts.length; i += 1) { const w = m.parts[i]!.weight; all += w; have += w * s.health[i]!; }
  return all > 0 ? have / all : 0;
}

/** The mean health of the parts in a role, 0..1: 1 when there are none, so a role nobody has costs nothing. */
export function roleHealth(m: DamageModel, s: DamageState, role: string): number {
  let sum = 0, n = 0;
  for (let i = 0; i < m.parts.length; i += 1) if (m.parts[i]!.role === role) { sum += s.health[i]!; n += 1; }
  return n ? sum / n : 1;
}

export const IMPACT_FIELDS = 11;
/** One writer, many readers, each with its own cursor. Old entries are overwritten, never allocated. */
export interface Impacts {
  /** All written so far: a new reader's cursor starts here. */
  readonly written: number;
  push(tick: number, kind: number, actor: number, other: number, x: number, y: number, z: number, nx: number, ny: number, nz: number, energy: number): void;
  /** Visits what's new since `cursor`, returning the next cursor. `at` indexes `data`. A reader that fell too far behind skips ahead. */
  read(cursor: number, visit: (data: Float64Array, at: number) => void): number;
}

export function createImpacts(capacity = 1024): Impacts {
  const data = new Float64Array(capacity * IMPACT_FIELDS);
  let written = 0;
  return {
    get written() { return written; },
    push(tick, kind, actor, other, x, y, z, nx, ny, nz, energy) {
      const o = (written % capacity) * IMPACT_FIELDS;
      data[o] = tick; data[o + 1] = kind; data[o + 2] = actor; data[o + 3] = other;
      data[o + 4] = x; data[o + 5] = y; data[o + 6] = z; data[o + 7] = nx; data[o + 8] = ny; data[o + 9] = nz; data[o + 10] = energy;
      written += 1;
    },
    read(cursor, visit) {
      for (let i = Math.max(cursor, written - capacity); i < written; i += 1) visit(data, (i % capacity) * IMPACT_FIELDS);
      return written;
    },
  };
}
