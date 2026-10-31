// Nested coordinate frames and a floating origin. A position is an Int32 sector
// plus an f64 local part, so it stays exact far past where one f64 would; the
// GPU only ever sees f32 offsets from the camera. Frames here translate and
// carry velocity. Spinning frames arrive with moving bodies.
//
// The floating origin rebases velocity as well as position, as KSP does. At
// orbital speed the local velocity is otherwise huge, and every integration step
// loses the small changes in it. A rebase changes the numbers, never the motion.
//
//   const origin = createFloatingOrigin({ frame: planet, threshold: 4096 });
//   const ship = origin.add(); origin.place(ship, position, velocity);
//   each frame: integrate ship; origin.advance(dt); origin.follow(ship);

export type Vec3 = [number, number, number];

/** Metres a sector spans: a power of two, so sector arithmetic is exact. */
export const SECTOR = 2 ** 24;

/** A place in a frame: `s * SECTOR + l`, with `l` kept within half a sector. */
export interface Position {
  s: [number, number, number];
  l: Vec3;
}

export function position(x = 0, y = 0, z = 0): Position {
  return normalised({ s: [0, 0, 0], l: [x, y, z] });
}

/** Moves whole sectors out of the local part. */
export function normalised(p: Position): Position {
  for (let i = 0; i < 3; i += 1) {
    const n = Math.round(p.l[i]! / SECTOR);
    if (n !== 0) { p.s[i] = (p.s[i]! + n) | 0; p.l[i] = p.l[i]! - n * SECTOR; }
  }
  return p;
}

/** `a - b` in metres: the sectors subtract first, so nearby far-out places lose nothing. */
export function offset(a: Position, b: Position, out: Vec3 = [0, 0, 0]): Vec3 {
  for (let i = 0; i < 3; i += 1) out[i] = (a.s[i]! - b.s[i]!) * SECTOR + (a.l[i]! - b.l[i]!);
  return out;
}

/** Moves a position by metres. */
export function shift(p: Position, d: readonly [number, number, number]): Position {
  for (let i = 0; i < 3; i += 1) p.l[i] = p.l[i]! + d[i]!;
  return normalised(p);
}

export function copy(p: Position): Position {
  return { s: [p.s[0], p.s[1], p.s[2]], l: [p.l[0], p.l[1], p.l[2]] };
}

/** A frame: where it sits in its parent, and how fast it moves there. A root has no parent. */
export interface Frame {
  readonly name: string;
  readonly parent: Frame | null;
  readonly at: Position;
  readonly velocity: Vec3;
}

export function createFrame(name: string, parent: Frame | null = null, at: Position = position(), velocity: Vec3 = [0, 0, 0]): Frame {
  return { name, parent, at, velocity };
}

/** A place and velocity in `frame`, expressed in `to`, an ancestor of it. */
export function toAncestor(frame: Frame, at: Position, velocity: Vec3, to: Frame): { at: Position; velocity: Vec3 } {
  const p = copy(at), v: Vec3 = [velocity[0], velocity[1], velocity[2]];
  for (let f: Frame = frame; f !== to; f = f.parent!) {
    if (!f.parent) throw new Error(`frames: ${to.name} is not an ancestor of ${frame.name}`);
    for (let i = 0; i < 3; i += 1) { p.s[i] = (p.s[i]! + f.at.s[i]!) | 0; p.l[i] = p.l[i]! + f.at.l[i]!; v[i] = v[i]! + f.velocity[i]!; }
    normalised(p);
  }
  return { at: p, velocity: v };
}

/** A place and velocity in `from`, expressed in `to`, through their root. Frames must share one. */
export function between(from: Frame, at: Position, velocity: Vec3, to: Frame): { at: Position; velocity: Vec3 } {
  let root = from;
  while (root.parent) root = root.parent;
  const up = toAncestor(from, at, velocity, root), zero: Vec3 = [0, 0, 0], there = toAncestor(to, position(), zero, root);
  const out = { at: up.at, velocity: [up.velocity[0] - there.velocity[0], up.velocity[1] - there.velocity[1], up.velocity[2] - there.velocity[2]] as Vec3 };
  for (let i = 0; i < 3; i += 1) { out.at.s[i] = (out.at.s[i]! - there.at.s[i]!) | 0; out.at.l[i] = out.at.l[i]! - there.at.l[i]!; }
  normalised(out.at);
  return out;
}

/** Something living in origin space: its offset from the origin, and its velocity relative to the origin's. */
export interface Body {
  readonly p: Vec3;
  readonly v: Vec3;
}

export interface FloatingOrigin {
  frame: Frame;
  /** The origin's place in the frame. */
  readonly at: Position;
  /** The origin's velocity in the frame. */
  readonly velocity: Vec3;
  /** How many rebases have happened (position and velocity counted together, per `follow`). */
  readonly rebases: number;
  add(): Body;
  remove(body: Body): void;
  /** Sets a body from a place and velocity in the frame. */
  place(body: Body, at: Position, velocity: Vec3): void;
  /** A body's place in the frame. */
  worldOf(body: Body, out?: Position): Position;
  /** A body's velocity in the frame. */
  velocityOf(body: Body, out?: Vec3): Vec3;
  /** A frame place as an offset from the origin (for the GPU, after subtracting the camera's). */
  local(at: Position, out?: Vec3): Vec3;
  /** Moves the origin along its velocity (bodies keep their offsets, so call this as you integrate them). */
  advance(dt: number): void;
  /** Moves the origin to another frame, onto `body`, which stands at this place and velocity there. Nothing else may live here. */
  enter(frame: Frame, body: Body, at: Position, velocity: Vec3): void;
  /** Rebases onto `body` if it has strayed past the thresholds. True if it did. */
  follow(body: Body): boolean;
}

export function createFloatingOrigin({ frame, threshold = 4096, speed = 256 }: { frame: Frame; threshold?: number; speed?: number }): FloatingOrigin {
  const at = position();
  const velocity: Vec3 = [0, 0, 0];
  const bodies = new Set<Body>();
  let rebases = 0;
  const origin: FloatingOrigin = {
    frame, at, velocity,
    get rebases() { return rebases; },
    add() { const b: Body = { p: [0, 0, 0], v: [0, 0, 0] }; bodies.add(b); return b; },
    remove(body) { bodies.delete(body); },
    place(body, place, v) {
      offset(place, at, body.p as Vec3);
      for (let i = 0; i < 3; i += 1) body.v[i] = v[i]! - velocity[i]!;
    },
    worldOf(body, out = position()) {
      for (let i = 0; i < 3; i += 1) { out.s[i] = at.s[i]!; out.l[i] = at.l[i]! + body.p[i]!; }
      return normalised(out);
    },
    velocityOf(body, out = [0, 0, 0]) {
      for (let i = 0; i < 3; i += 1) out[i] = velocity[i]! + body.v[i]!;
      return out;
    },
    local(place, out = [0, 0, 0]) { return offset(place, at, out); },
    enter(next, body, place, v) {
      origin.frame = next;
      for (let i = 0; i < 3; i += 1) {
        at.s[i] = place.s[i]!; at.l[i] = place.l[i]!; velocity[i] = v[i]!;
        (body.p as Vec3)[i] = 0; (body.v as Vec3)[i] = 0;
      }
      rebases += 1;
    },
    advance(dt) { shift(at, [velocity[0] * dt, velocity[1] * dt, velocity[2] * dt]); },
    follow(body) {
      const far = Math.max(Math.abs(body.p[0]), Math.abs(body.p[1]), Math.abs(body.p[2])) > threshold;
      const fast = Math.max(Math.abs(body.v[0]), Math.abs(body.v[1]), Math.abs(body.v[2])) > speed;
      if (!far && !fast) return false;
      if (far) {
        const d: Vec3 = [body.p[0], body.p[1], body.p[2]];
        shift(at, d);
        for (const b of bodies) for (let i = 0; i < 3; i += 1) (b.p as Vec3)[i] = b.p[i]! - d[i]!;
      }
      if (fast) {
        const d: Vec3 = [body.v[0], body.v[1], body.v[2]];
        for (let i = 0; i < 3; i += 1) velocity[i] = velocity[i]! + d[i]!;
        for (const b of bodies) for (let i = 0; i < 3; i += 1) (b.v as Vec3)[i] = b.v[i]! - d[i]!;
      }
      rebases += 1;
      return true;
    },
  };
  return origin;
}
