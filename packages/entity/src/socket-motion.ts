import type { AttachmentAxes, AttachmentPoint } from "./attachment-audit.ts";

type Axes = AttachmentAxes;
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
  return (parent: SocketMotionFrame, bindOffset: AttachmentPoint, drive: SocketMotionDrive = {}, bindAxes: Axes = IDENTITY) => {
    const requested = {
      slideM: requestedValue(drive.slideM, slide, drive.signals),
      rotationRad: requestedValue(drive.rotationRad, rotation, drive.signals),
    };
    const slideM = value(requested.slideM, slide), rotationRad = value(requested.rotationRad, rotation);
    const sine = Math.sin(rotationRad), cosine = Math.cos(rotationRad);
    const local = (q: AttachmentPoint) => rotation && rotationRad ? rotate(q, rotation.axis, sine, cosine) : q;
    const moved = slide && slideM ? offset(local(bindOffset), slide.axis, slideM) : local(bindOffset);
    const axes = bindAxes.map(axis => orient(parent.axes, local(axis))) as unknown as Axes;
    return { p: offset(parent.p, orient(parent.axes, moved)), axes, requested, applied: { slideM, rotationRad } };
  };
}

/** A generated part's socket, in its parent's bind space. */
export interface SocketRigPart {
  readonly id: string;
  /** Omit for a direct child of the solved root supplied by the host. */
  readonly parent?: string;
  readonly bind: SocketMotionFrame;
  readonly motion?: SocketMotionRecipe;
}

const finitePoint = (p: AttachmentPoint) => p.length === 3 && p.every(Number.isFinite);

function validBind(bind: SocketMotionFrame): boolean {
  if (!finitePoint(bind.p) || bind.axes.length !== 3 || !bind.axes.every(finitePoint)) return false;
  const [x,y,z] = bind.axes;
  const dot = (a: AttachmentPoint,b: AttachmentPoint) => a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
  const cross: AttachmentPoint = [x[1]*y[2]-x[2]*y[1],x[2]*y[0]-x[0]*y[2],x[0]*y[1]-x[1]*y[0]];
  return bind.axes.every(axis=>Math.abs(dot(axis,axis)-1)<1e-4)
    && [dot(x,y),dot(x,z),dot(y,z)].every(value=>Math.abs(value)<1e-4)
    && dot(cross,z)>.9999;
}

/** Compile a part hierarchy once, then resolve each world frame from the live
 * parent on every pose. Meshes consume the resulting frame by part id. */
export function compileSocketRig(parts: readonly SocketRigPart[]) {
  if (!parts.length) throw new RangeError("A socket rig requires at least one part");
  const byId = new Map<string,SocketRigPart>();
  for (const part of parts) {
    if (!part.id.trim() || byId.has(part.id) || !validBind(part.bind)) {
      throw new RangeError(`Invalid or duplicate socket rig part: ${part.id}`);
    }
    byId.set(part.id,part);
  }
  const active = new Set<string>(), done = new Set<string>();
  const ordered: {
    id:string; parent?:string; bind:SocketMotionFrame; apply:ReturnType<typeof compileSocketMotion>;
  }[] = [];
  function visit(id: string) {
    if (done.has(id)) return;
    if (active.has(id)) throw new RangeError(`Cyclic socket rig parent: ${id}`);
    const part = byId.get(id);
    if (!part) throw new RangeError(`Missing socket rig parent: ${id}`);
    active.add(id);
    if (part.parent !== undefined) visit(part.parent);
    active.delete(id);
    done.add(id);
    ordered.push({id,parent:part.parent,bind:{
      p:[...part.bind.p],axes:part.bind.axes.map(axis=>[...axis]) as unknown as Axes,
    },apply:compileSocketMotion(part.motion ?? {})});
  }
  for (const part of parts) visit(part.id);
  return (root:SocketMotionFrame,drives?:Readonly<Record<string,SocketMotionDrive>>) => {
    const frames = new Map<string,ReturnType<ReturnType<typeof compileSocketMotion>>>();
    for (const {id,parent,bind,apply} of ordered) {
      const drive = drives && Object.hasOwn(drives,id) ? drives[id] : undefined;
      frames.set(id,apply(parent === undefined ? root : frames.get(parent)!,bind.p,drive,bind.axes));
    }
    return frames;
  };
}
