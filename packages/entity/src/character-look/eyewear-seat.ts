// All positions and distances are metres. The wearer supplies their measured
// head surface, and the frame supplies its own nose supports and collision mesh.
type Point = readonly [number, number, number];

export type EyewearNoseSupport = "bridge" | "pad-left" | "pad-right";
export interface EyewearContactPatch {
  readonly name: EyewearNoseSupport;
  readonly points: readonly Point[];
}

export interface EyewearNoseLandmarks {
  readonly bridge: Point;
  readonly pads: readonly [left: Point, right: Point] | null;
}

const finitePoint = (p: Point) => p.every(Number.isFinite);

/** Measure the ridge and both flanks from the actual fitted face. A mesh
 * without a nose sample returns no landmark, never a sentinel coordinate. */
export function measureEyewearNose(
  positions: ArrayLike<number>, bridgeY: number, padY: number,
): EyewearNoseLandmarks | null {
  const ridge = (atY: number): number | null => {
    let candidate: number | null = null, best = Infinity;
    for (let i = 0; i + 2 < positions.length; i += 3) {
      const x = positions[i]!, y = positions[i + 1]!, z = positions[i + 2]!;
      if (Math.abs(x) > .008 || Math.abs(y - atY) > .009 || z <= .02) continue;
      const score = Math.abs(y - atY) + Math.abs(x) * .45;
      if (score < best || (score === best && z > (candidate ?? -Infinity))) {
        best = score;
        candidate = z;
      }
    }
    return candidate;
  };
  const bridgeZ = ridge(bridgeY);
  if (bridgeZ === null) return null;
  const padRidge = ridge(padY);
  if (padRidge === null) return { bridge: [0, bridgeY, bridgeZ], pads: null };

  const flank = (side: 1 | -1): Point | null => {
    let point: Point | null = null, best = 1;
    const zTarget = padRidge - .0075;
    for (let i = 0; i + 2 < positions.length; i += 3) {
      const x = positions[i]!, y = positions[i + 1]!, z = positions[i + 2]!;
      if (side * x < .0025 || side * x > .027) continue;
      const cost = ((y - padY) / .006) ** 2 + ((z - zTarget) / .006) ** 2;
      if (cost >= best) continue;
      best = cost;
      point = [x, y, z];
    }
    return point;
  };
  const left = flank(1), right = flank(-1);
  return { bridge: [0, bridgeY, bridgeZ], pads: left && right ? [left, right] : null };
}

const length = (p: Point) => Math.hypot(...p);
const dot = (a: Point, b: Point) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: Point, b: Point): Point =>
  [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const add = (a: Point, b: Point): Point => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a: Point, b: Point): Point => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const scale = (a: Point, s: number): Point => [a[0] * s, a[1] * s, a[2] * s];
const unit = (p: Point, fallback: Point): Point => length(p) > 1e-9 ? scale(p, 1 / length(p)) : fallback;

export interface EyewearNosePad {
  readonly pos: readonly number[];
  readonly nor: readonly number[];
  readonly ix: readonly number[];
  readonly face: readonly Point[];
  readonly mount: Point;
}

/** A closed, shallow silicone pad. `contact` lies on its inner face. `outward`
 * points off the nose. The frame's metal arm attaches at the separate mount. */
export function eyewearNosePad(
  contact: Point, outward: Point, size: Point = [.0035, .007, .00135],
): EyewearNosePad {
  if (!finitePoint(contact) || !finitePoint(outward) || !finitePoint(size) || size.some(x => x <= 0)) {
    throw new RangeError("Nose pad needs a finite contact, normal and positive dimensions");
  }
  const normal = unit(outward, [0, 0, 1]);
  const along = unit(sub([0, 1, 0], scale(normal, normal[1])), [0, 0, 1]);
  const across = cross(along, normal);
  const slim = size[0] / 2, tall = size[1] / 2, thick = size[2];
  const mount = add(contact, scale(normal, thick));
  const pos: number[] = [...contact], nor: number[] = [...scale(normal, -1)], ix: number[] = [];
  const face: Point[] = [contact];
  const rings = [[.74, 0], [1, .28], [1, .72], [.72, 1]] as const;
  const count = 16;
  for (const [ring, [width, depth]] of rings.entries()) {
    for (let i = 0; i < count; i++) {
      const a = i * 2 * Math.PI / count;
      const c = Math.cos(a), s = Math.sin(a);
      const offset = add(scale(across, c * slim * width), scale(along, s * tall * width));
      const p = add(add(contact, offset), scale(normal, depth * thick));
      const n = unit(add(add(scale(across, c * .6), scale(along, s * .6)), scale(normal, depth * 2 - 1)), normal);
      pos.push(...p); nor.push(...n);
      if (ring === 0 && i % 4 === 0) face.push(p);
    }
  }
  const cap = pos.length / 3;
  pos.push(...mount); nor.push(...normal);
  for (let i = 0; i < count; i++) {
    const j = (i + 1) % count;
    ix.push(0, 1 + j, 1 + i);
    for (let ring = 0; ring < rings.length - 1; ring++) {
      const a = 1 + ring * count + i, b = 1 + ring * count + j;
      ix.push(a, b, a + count, b, b + count, a + count);
    }
    const back = 1 + (rings.length - 1) * count;
    ix.push(cap, back + i, back + j);
  }
  return { pos, nor, ix, face, mount };
}

export interface EyewearSeatInput {
  readonly base: Point;
  readonly ears: readonly [left: Point, right: Point];
  /** Contact surfaces of the bridge or both pads, in frame coordinates. */
  readonly supports: readonly EyewearContactPatch[];
  /** Rim, lens, arms of the nose pad, and other parts that cannot enter skin. */
  readonly obstacles: readonly Point[];
  readonly skin: (point: Point) => number;
  readonly massG: number;
  /** Head-space gravity at rest. Grounded friction holds the result on the head. */
  readonly gravity?: Point;
  readonly topY?: number;
}

export interface EyewearSeatResult {
  readonly status: "seated" | "one-sided" | "floating" | "obstructed";
  readonly position: Point;
  readonly axis: Point;
  readonly pitch: number;
  readonly slide: number;
  readonly minimumAir: number;
  readonly contacts: readonly { name: EyewearNoseSupport; air: number; at: Point }[];
}

export const EYEWEAR_SEAT_AIR = .00025;
export const EYEWEAR_CONTACT_AIR = .0012;
const TILT: readonly [number, number] = [-.16, .30];
const MAX_SLIDE = .01;
const rotate = (point: Point, axis: Point, angle: number): Point => {
  const c = Math.cos(angle), s = Math.sin(angle);
  return add(add(scale(point, c), scale(cross(axis, point), s)), scale(axis, dot(point, axis) * (1 - c)));
};

export function transformEyewearPoint(point: Point, seat: Pick<EyewearSeatResult, "position" | "axis" | "pitch">): Point {
  return add(rotate(point, seat.axis, seat.pitch), seat.position);
}

/** Bounded perched rest about the measured ear line. Pads must both contact
 * the nose to report a full seat; cheek contact cannot stand in for a pad.
 * Search the feasible range before refining because clearance need not be
 * monotone as a lens passes the brow and cheek. */
export function seatEyewearOnHead(input: EyewearSeatInput): EyewearSeatResult {
  if (!input.supports.length || input.supports.some(patch => !patch.points.length) ||
    !finitePoint(input.base) || input.ears.some(p => !finitePoint(p)) || !Number.isFinite(input.massG)) {
    throw new RangeError("Eyewear seat requires measured ears, frame and nose supports");
  }
  const pivot = scale(add(input.ears[0], input.ears[1]), .5);
  const axis = unit(sub(input.ears[0], input.ears[1]), [1, 0, 0]);
  const down = unit(input.gravity ?? [0, -1, 0], [0, -1, 0]);
  const preferred = Math.max(0, Math.min(.003, input.massG * .00006));
  const frames = input.supports.flatMap(p => p.points);
  const centre = scale(frames.reduce(add, [0, 0, 0]), 1 / frames.length);
  type Candidate = EyewearSeatResult & { rank: number; score: number };

  function sample(pitch: number, slide: number): Candidate {
    const position = add(pivot, rotate(sub(add(input.base, [0, 0, slide]), pivot), axis, pitch));
    const t = { position, axis, pitch };
    let minimumAir = Infinity, top = -Infinity;
    const air = (point: Point): number => {
      const p = transformEyewearPoint(point, t);
      const distance = input.skin(p);
      top = Math.max(top, p[1]);
      const d = Number.isFinite(distance) ? distance : -Infinity;
      minimumAir = Math.min(minimumAir, d);
      return d;
    };
    const contacts = input.supports.map(({ name, points }) => {
      let best = Infinity, at = points[0]!;
      for (const p of points) {
        const d = air(p);
        if (d < best) { best = d; at = p; }
      }
      return { name, air: best, at: transformEyewearPoint(at, t) };
    });
    for (const point of input.obstacles) air(point);
    const capContact = input.topY === undefined ? Infinity : input.topY - top;
    const collision = Math.min(minimumAir - EYEWEAR_SEAT_AIR, capContact);
    const count = contacts.filter(c => c.air <= EYEWEAR_CONTACT_AIR).length;
    const status = collision < 0 ? "obstructed" : count === contacts.length ? "seated" : count ? "one-sided" : "floating";
    const rank = status === "seated" ? 0 : status === "one-sided" ? 1 : status === "floating" ? 2 : 3;
    const gap = Math.max(...contacts.map(c => c.air));
    const weight = dot(transformEyewearPoint(centre, t), down);
    const score = collision < 0 ? -collision : gap - weight * .10 + Math.abs(slide - preferred) * .45;
    return { ...t, slide, status, contacts, minimumAir, rank, score };
  }

  let best = sample(0, preferred);
  const consider = (pitch: number, slide: number) => {
    if (pitch < TILT[0] || pitch > TILT[1] || slide < 0 || slide > MAX_SLIDE) return;
    const option = sample(pitch, slide);
    if (option.rank < best.rank || (option.rank === best.rank && option.score < best.score)) best = option;
  };

  const pitchStep = .023, slideStep = .00125;
  for (let i = 0; i <= 20; i++) {
    for (let j = 0; j <= 8; j++) consider(TILT[0] + i * pitchStep, j * slideStep);
  }
  for (const fraction of [.25, .0625]) {
    const { pitch, slide } = best;
    for (let i = -4; i <= 4; i++) {
      for (let j = -4; j <= 4; j++) consider(pitch + i * pitchStep * fraction, slide + j * slideStep * fraction);
    }
  }
  const { status, position, pitch, slide, minimumAir, contacts } = best;
  return { status, position, axis, pitch, slide, minimumAir, contacts };
}
