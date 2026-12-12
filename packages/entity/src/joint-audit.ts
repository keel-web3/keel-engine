import type { AttachmentFrame, AttachmentPoint } from "./attachment-audit.ts";

export interface JointLimitDeclaration {
  readonly id: string;
  readonly parent: string;
  readonly pivot: string;
  readonly child: string;
  /** Degrees away from straight. Optional hinge axis gives the range a sign. */
  readonly minDeg: number;
  readonly maxDeg: number;
  readonly hinge?: { readonly anchor: string; readonly axis: 0 | 1 | 2; readonly sign?: -1 | 1 };
}

export interface JointSample {
  readonly id: string;
  readonly tick: number;
  readonly seconds?: number;
  readonly deg: number | null;
  readonly minDeg: number;
  readonly maxDeg: number;
  readonly status: "ok" | "missing-anchor" | "invalid-chain" | "outside-limit";
}

const norm = ([x, y, z]: AttachmentPoint) => Math.hypot(x, y, z);
const dot = (a: AttachmentPoint, b: AttachmentPoint) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const sub = (a: AttachmentPoint, b: AttachmentPoint): AttachmentPoint => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const cross = (a: AttachmentPoint, b: AttachmentPoint): AttachmentPoint =>
  [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];

function angle(incoming: AttachmentPoint, outgoing: AttachmentPoint, hinge?: AttachmentPoint, sign = 1): number {
  if (hinge) {
    const axisLength = norm(hinge);
    if (!(axisLength > 1e-9 && Number.isFinite(axisLength))) return NaN;
    const axis = hinge.map(component => component / axisLength) as unknown as AttachmentPoint;
    const planar = (v: AttachmentPoint) => sub(v, axis.map(value => value * dot(v, axis)) as unknown as AttachmentPoint);
    const a = planar(incoming), b = planar(outgoing);
    if (!(norm(a) > 1e-9 && norm(b) > 1e-9)) return NaN;
    return sign * Math.atan2(dot(cross(a, b), axis), dot(a, b)) * 180 / Math.PI;
  }
  if (!(norm(incoming) > 1e-9 && norm(outgoing) > 1e-9)) return NaN;
  return Math.atan2(norm(cross(incoming, outgoing)), dot(incoming, outgoing)) * 180 / Math.PI;
}

/** Evaluate asset-authored joint range limits on solved or rendered landmarks. */
export function auditJointLimits(declarations: readonly JointLimitDeclaration[], frames: Iterable<AttachmentFrame>) {
  const ids = new Set<string>();
  for (const { id, parent, pivot, child, minDeg, maxDeg, hinge } of declarations) {
    if (!id.trim() || ids.has(id) || [parent, pivot, child].some(name => !name.trim())
        || new Set([parent, pivot, child]).size !== 3 || !Number.isFinite(minDeg) || !Number.isFinite(maxDeg)
        || minDeg < (hinge ? -180 : 0) || maxDeg > 180 || minDeg > maxDeg
        || (hinge && (!hinge.anchor.trim() || ![0, 1, 2].includes(hinge.axis) || ![-1, 1].includes(hinge.sign ?? 1)))) {
      throw new RangeError(`Invalid joint declaration: ${id}`);
    }
    ids.add(id);
  }
  const samples: JointSample[] = [];
  let previousTick = -1;
  for (const frame of frames) {
    if (!Number.isSafeInteger(frame.tick) || frame.tick <= previousTick) throw new RangeError("Joint audit ticks must increase");
    previousTick = frame.tick;
    const get = (name: string) => Object.hasOwn(frame.anchors, name) ? frame.anchors[name] : undefined;
    for (const { id, parent, pivot, child, hinge, minDeg, maxDeg } of declarations) {
      const a = get(parent)?.p, b = get(pivot)?.p, c = get(child)?.p;
      const axis = hinge ? get(hinge.anchor)?.axes?.[hinge.axis] : undefined;
      const missing = !a || !b || !c || (hinge && !axis);
      const deg = missing ? NaN : angle(sub(b, a), sub(c, b), axis, hinge?.sign);
      const status: JointSample["status"] = missing ? "missing-anchor" : !Number.isFinite(deg) ? "invalid-chain"
        : deg < minDeg - 1e-6 || deg > maxDeg + 1e-6 ? "outside-limit" : "ok";
      samples.push({ id, tick: frame.tick, ...(frame.seconds === undefined ? {} : { seconds: frame.seconds }), deg: Number.isFinite(deg) ? deg : null, minDeg, maxDeg, status });
    }
  }
  if (previousTick < 0 && declarations.length) throw new RangeError("A joint audit needs at least one posed frame");
  const errors = samples.filter(sample => sample.status !== "ok");
  return { ok: errors.length === 0, errors, samples };
}

export interface JointSurfaceLimits {
  /** Maximum dihedral angle that the pose may add to a bind-surface edge. */
  readonly addedBendDeg: number;
  /** Posed edge length divided by bind length. */
  readonly minLengthRatio: number;
  readonly maxLengthRatio: number;
}

interface SurfaceEdge {
  readonly vertices: [number, number];
  readonly faces: { bind: AttachmentPoint; posed: AttachmentPoint | null }[];
}

/** Inspect indexed bind and posed meshes in the same units. A caller selects
 * the joint region in bind space, so the sample follows the mesh in motion.
 * Material normals, lighting, and existing authored creases do not affect verdicts. */
export function auditJointSurface(input: {
  readonly bind: ArrayLike<number>;
  readonly posed: ArrayLike<number>;
  readonly indices: ArrayLike<number>;
  readonly center: AttachmentPoint;
  readonly radius: number;
  readonly limits: JointSurfaceLimits;
}) {
  const { bind, posed, indices, center, radius, limits } = input;
  if (bind.length !== posed.length || bind.length % 3 || indices.length % 3
    || ![...center, radius, limits.addedBendDeg, limits.minLengthRatio, limits.maxLengthRatio].every(Number.isFinite)
    || radius <= 0 || limits.addedBendDeg < 0 || limits.addedBendDeg > 180
    || limits.minLengthRatio <= 0 || limits.minLengthRatio > 1 || limits.maxLengthRatio < 1) {
    throw new RangeError("Invalid joint surface declaration");
  }
  const vertex = (buffer: ArrayLike<number>, i: number): AttachmentPoint =>
    [buffer[3 * i]!, buffer[3 * i + 1]!, buffer[3 * i + 2]!];
  const normal = (a: AttachmentPoint, b: AttachmentPoint, c: AttachmentPoint) => {
    const n = cross(sub(b, a), sub(c, a));
    const length = norm(n);
    return length > 1e-12 ? [n[0] / length, n[1] / length, n[2] / length] as const : null;
  };
  const edges = new Map<string, SurfaceEdge>();
  let degenerateFaces = 0;
  for (let t = 0; t < indices.length; t += 3) {
    const ids = [indices[t]!, indices[t + 1]!, indices[t + 2]!] as const;
    if (ids.some(i => !Number.isInteger(i) || i < 0 || i >= bind.length / 3)) {
      throw new RangeError("Invalid joint surface index");
    }
    const [a, b, c] = ids.map(i => vertex(bind, i)) as [AttachmentPoint, AttachmentPoint, AttachmentPoint];
    if ([a, b, c].some(p => norm(sub(p, center)) > radius)) continue;
    const bindNormal = normal(a, b, c);
    if (!bindNormal) continue;
    const [p, q, r] = ids.map(i => vertex(posed, i)) as [AttachmentPoint, AttachmentPoint, AttachmentPoint];
    if (![...p, ...q, ...r].every(Number.isFinite)) throw new RangeError("Non-finite posed joint surface");
    const posedNormal = normal(p, q, r);
    if (!posedNormal) degenerateFaces++;
    for (const [a, b] of [[ids[0], ids[1]], [ids[1], ids[2]], [ids[2], ids[0]]] as const) {
      const i = Math.min(a, b), j = Math.max(a, b);
      const key = i + ":" + j;
      let edge = edges.get(key);
      if (!edge) edges.set(key, edge = { vertices: [i, j], faces: [] });
      edge.faces.push({ bind: bindNormal, posed: posedNormal });
    }
  }
  let sampledEdges = 0, bentEdges = 0, stretchedEdges = 0, compressedEdges = 0;
  let worstBend: { edge: [number, number]; bindDeg: number; posedDeg: number; addedDeg: number } | null = null;
  let minLengthRatio: number | null = null, maxLengthRatio: number | null = null;
  for (const { vertices, faces } of edges.values()) {
    if (faces.length !== 2) continue;
    sampledEdges++;
    const [a, b] = vertices;
    const ratio = norm(sub(vertex(posed, a), vertex(posed, b))) / norm(sub(vertex(bind, a), vertex(bind, b)));
    minLengthRatio = Math.min(minLengthRatio ?? ratio, ratio);
    maxLengthRatio = Math.max(maxLengthRatio ?? ratio, ratio);
    if (ratio < limits.minLengthRatio - 1e-6) compressedEdges++;
    if (ratio > limits.maxLengthRatio + 1e-6) stretchedEdges++;
    const [left, right] = faces;
    if (!left!.posed || !right!.posed) continue;
    const bindDeg = angle(left!.bind, right!.bind), posedDeg = angle(left!.posed, right!.posed);
    const addedDeg = Math.max(0, posedDeg - bindDeg);
    if (addedDeg > limits.addedBendDeg + 1e-6) bentEdges++;
    if (!worstBend || addedDeg > worstBend.addedDeg) worstBend = { edge: vertices, bindDeg, posedDeg, addedDeg };
  }
  const status = degenerateFaces || bentEdges || compressedEdges || stretchedEdges ? "outside-limit"
    : sampledEdges ? "ok" : "insufficient-surface";
  return { status, sampledEdges, degenerateFaces, bentEdges, stretchedEdges, compressedEdges,
    minLengthRatio, maxLengthRatio, worstBend, limits } as const;
}
