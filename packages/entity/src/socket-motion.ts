import type { AttachmentPoint } from "./attachment-audit.ts";

type Axes = readonly [AttachmentPoint, AttachmentPoint, AttachmentPoint];
type Limit = readonly [min: number, max: number];
interface Channel {
  readonly axis: AttachmentPoint;
  readonly range?: Limit;
  /** Map a named upstream value into this channel's units, before applying stops. */
  readonly source?: { readonly name: string; readonly scale?: number; readonly bias?: number };
}

export interface SocketMotionRecipe {
  /** Translation in parent-local metres. Omit to lock this channel. */
  readonly slide?: Channel;
  /** Rotation in radians about the parent-local pivot. Omit to lock this channel. */
  readonly rotate?: Channel;
}

export interface SocketMotionDrive {
  readonly slideM?: number;
  readonly rotationRad?: number;
  readonly signals?: Readonly<Record<string, number>>;
}

export interface SocketMotionFrame {
  readonly p: AttachmentPoint;
  readonly axes: Axes;
}

const IDENTITY: Axes = [[1, 0, 0], [0, 1, 0], [0, 0, 1]];
const offset = (a: AttachmentPoint, b: AttachmentPoint, k = 1): AttachmentPoint =>
  [a[0] + k * b[0], a[1] + k * b[1], a[2] + k * b[2]];

function channel(input: Channel | undefined) {
  if (!input) return undefined;
  const [x, y, z] = input.axis;
  const n = Math.hypot(x, y, z), { range, source } = input;
  if (!Number.isFinite(n) || n <= 1e-9
      || (range && (!range.every(Number.isFinite) || range[0] > range[1]))
      || (source && (!source.name.trim() || !Number.isFinite(source.scale ?? 1) || !Number.isFinite(source.bias ?? 0)))) {
    throw new RangeError("Socket channels need a finite nonzero axis and ordered finite stops and sources");
  }
  return { axis: [x / n, y / n, z / n] as const, range: range && [...range] as Limit, source: source && { ...source } };
}

function requestedValue(direct: number | undefined, spec: ReturnType<typeof channel>, signals: SocketMotionDrive["signals"]): number {
  if (direct !== undefined) return direct;
  const source = spec?.source;
  if (!source) return 0;
  const input = signals && Object.hasOwn(signals, source.name) ? signals[source.name] : undefined;
  if (input === undefined) throw new RangeError(`Missing socket drive signal: ${source.name}`);
  return input * (source.scale ?? 1) + (source.bias ?? 0);
}
function value(request: number, spec: ReturnType<typeof channel>): number {
  if (!Number.isFinite(request)) throw new RangeError("Socket drive must be finite");
  if (!spec) return 0;
  return spec.range ? Math.max(spec.range[0], Math.min(spec.range[1], request)) : request;
}

function rotate(q: AttachmentPoint, [x, y, z]: AttachmentPoint, sine: number, cosine: number): AttachmentPoint {
  const [a, b, c] = q;
  const along = (a * x + b * y + c * z) * (1 - cosine);
  return [
    a * cosine + (y * c - z * b) * sine + x * along,
    b * cosine + (z * a - x * c) * sine + y * along,
    c * cosine + (x * b - y * a) * sine + z * along,
  ];
}
function orient([a, b, c]: Axes, [x, y, z]: AttachmentPoint): AttachmentPoint {
  return [x * a[0] + y * b[0] + z * c[0], x * a[1] + y * b[1] + z * c[1], x * a[2] + y * b[2] + z * c[2]];
}

/** Prepare parent-local drives once. Evaluate from the current solved parent and a child bind offset. */
export function compileSocketMotion(recipe: SocketMotionRecipe) {
  const slide = channel(recipe.slide), rotation = channel(recipe.rotate);
  return (parent: SocketMotionFrame, bindOffset: AttachmentPoint, drive: SocketMotionDrive = {}) => {
    const requested = {
      slideM: requestedValue(drive.slideM, slide, drive.signals),
      rotationRad: requestedValue(drive.rotationRad, rotation, drive.signals),
    };
    const slideM = value(requested.slideM, slide), rotationRad = value(requested.rotationRad, rotation);
    const sine = Math.sin(rotationRad), cosine = Math.cos(rotationRad);
    const local = (q: AttachmentPoint) => rotation && rotationRad ? rotate(q, rotation.axis, sine, cosine) : q;
    const moved = slide && slideM ? offset(local(bindOffset), slide.axis, slideM) : local(bindOffset);
    const axes = IDENTITY.map(axis => orient(parent.axes, local(axis))) as unknown as Axes;
    return { p: offset(parent.p, orient(parent.axes, moved)), axes, requested, applied: { slideM, rotationRad } };
  };
}
