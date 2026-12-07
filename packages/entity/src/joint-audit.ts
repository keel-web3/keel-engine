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
