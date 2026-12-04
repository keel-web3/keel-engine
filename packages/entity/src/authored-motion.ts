import { blendPoses, type ClipPose } from "./clips.ts";

export type MotionVector = readonly [number, number, number];
export type MotionEase = "linear" | "smooth" | "hold" | "ease-in" | "ease-out";
export type MotionChannel = "position" | "rotation" | "weight";
export type MotionKey = Readonly<{ at: number; value: number | MotionVector; ease?: MotionEase }>;
export type MotionTrack<Target extends string> = Readonly<{
  target: Target; channel: MotionChannel; space?: Target; keys: readonly MotionKey[];
}>;
export type MotionSample<Target extends string> = Omit<MotionTrack<Target>, "keys"> & {
  value: number | MotionVector;
};

const zero: MotionVector = [0, 0, 0];
const clamp = (u: number) => Math.min(1, Math.max(0, u));
export const smoothMotion = (u: number) => u * u * (3 - 2 * u);

function easeAt(u: number, ease: MotionEase = "linear") {
  switch (ease) {
    case "smooth": return smoothMotion(u);
    case "hold": return 0;
    case "ease-in": return u * u;
    case "ease-out": return 1 - (1 - u) * (1 - u);
    default: return u;
  }
}

function interpolate<T extends string>(track: MotionTrack<T>, u: number): number | MotionVector {
  const { keys, channel } = track;
  const i = keys.findIndex(key => key.at > u);
  if (i < 0) return keys.at(-1)!.value;
  if (i === 0) return keys[0]!.value;
  const a = keys[i - 1]!, b = keys[i]!;
  const f = easeAt((u - a.at) / (b.at - a.at), a.ease);
  const lerp = (x: number, y: number) => {
    let delta = y - x;
    if (channel === "rotation") {
      if (delta > Math.PI) delta -= 2 * Math.PI;
      if (delta < -Math.PI) delta += 2 * Math.PI;
    }
    return x + delta * f;
  };
  if (typeof a.value === "number") return lerp(a.value, b.value as number);
  const end = b.value as MotionVector;
  return [lerp(a.value[0], end[0]), lerp(a.value[1], end[1]), lerp(a.value[2], end[2])];
}

/** The owner validates and decodes the wire format. Keys and their times are already canonical here. */
export function sampleClipTracks<T extends string>(tracks: readonly MotionTrack<T>[], progress: number, hasTarget?: (id: T) => boolean) {
  const skipped = new Set<T>();
  const present = tracks.filter(({ target, space }) => {
    const missing = hasTarget ? [target, space].filter((id): id is T => id !== undefined && !hasTarget(id)) : [];
    for (const id of missing) skipped.add(id);
    return missing.length === 0;
  });
  const ordered: MotionSample<T>[] = [];
  const emitted = new Set<MotionTrack<T>>(), visiting = new Set<MotionTrack<T>>();
  function emit(track: MotionTrack<T>) {
    if (emitted.has(track)) return;
    if (visiting.has(track)) throw new Error("Cycle in motion anchor tracks");
    visiting.add(track);
    const { target, channel, space } = track;
    if (space !== undefined) for (const anchor of present) if (anchor.target === space) emit(anchor);
    ordered.push({ target, channel, ...(space === undefined ? {} : { space }), value: interpolate(track, progress) });
    emitted.add(track);
    visiting.delete(track);
  }
  for (const track of present) emit(track);
  return { tracks: ordered, skipped: [...skipped] };
}

/** A host can resolve a pin after applying its parent (for example, a moving hinge). */
export type MotionPointResolver = (offset: MotionVector) => MotionVector | undefined;
export type MotionAnchorMap<T extends string> = Readonly<Partial<Record<T, MotionPointResolver>>>;

export function bindMotionPoint<T extends string>(sample: MotionSample<T> | undefined, anchors: MotionAnchorMap<T>, offset = zero) {
  if (sample?.channel !== "position" || sample.space === undefined || typeof sample.value === "number") return;
  const [x, y, z] = sample.value;
  const resolve = anchors[sample.space];
  return resolve?.([x + offset[0], y + offset[1], z + offset[2]]);
}

export type ClipEvent<Cue> = Readonly<{ at: number; cue: Cue }>;
export type ClipSegment<Pose, Cue> = Readonly<{
  duration: number;
  sample: (fraction: number) => Pose;
  direction?: "reverse";
  ease?: "smooth";
  blendIn?: number;
  events?: readonly ClipEvent<Cue>[];
}>;

function timeOfProgress(at: number, ease?: "smooth") {
  if (ease === undefined || at === 0 || at === 1) return at;
  let lo = 0, hi = 1;
  for (let i = 0; i < 48; i++) {
    const mid = (lo + hi) / 2;
    if (smoothMotion(mid) < at) lo = mid;
    else hi = mid;
  }
  return (lo + hi) / 2;
}

/** Holds the previous endpoint during blend-in. Reverse segments have no forward-only effects. */
export function sequenceClips<Pose, Cue>(segments: readonly ClipSegment<Pose, Cue>[], blend?: (from: Pose, to: Pose, amount: number) => Pose) {
  if (!segments.length) throw new Error("Expected at least one clip segment");
  let duration = 0;
  const events: ClipEvent<Cue>[] = [];
  const entries = segments.map((segment, i) => {
    const start = duration;
    const fade = segment.blendIn ?? 0;
    if (!(segment.duration > 0 && Number.isFinite(segment.duration)) || !(fade >= 0 && fade <= segment.duration) || (fade && (!blend || i === 0))) {
      throw new Error("Invalid clip duration or blend-in");
    }
    duration += segment.duration;
    for (const { at, cue } of segment.events ?? []) {
      if (!(at >= 0 && at <= 1)) throw new Error("Invalid clip event time");
      if (segment.direction !== "reverse") events.push({ at: start + timeOfProgress(at, segment.ease) * segment.duration, cue });
    }
    return { segment: { ...segment }, start, end: duration, fade };
  });
  events.sort((a, b) => a.at - b.at);
  const atFraction = (segment: ClipSegment<Pose, Cue>, u: number) => {
    const progress = easeAt(u, segment.ease);
    return segment.sample(segment.direction === "reverse" ? 1 - progress : progress);
  };
  return {
    duration,
    sample(seconds: number): Pose {
      if (!Number.isFinite(seconds)) throw new Error("Invalid clip time");
      const found = entries.findIndex(entry => seconds < entry.end - 1e-9);
      const i = found < 0 ? entries.length - 1 : found;
      const entry = entries[i]!;
      const elapsed = seconds - entry.start;
      const pose = atFraction(entry.segment, clamp(elapsed / entry.segment.duration));
      return blend && entry.fade > 0 && elapsed < entry.fade
        ? blend(atFraction(entries[i - 1]!.segment, 1), pose, smoothMotion(clamp(elapsed / entry.fade)))
        : pose;
    },
    cuesBetween(previous: number, current: number): Cue[] {
      if (!(Number.isFinite(previous) && Number.isFinite(current))) throw new Error("Invalid cue time");
      if (current <= previous) return [];
      return events.filter(({ at }) => at > previous && at <= current).map(({ cue }) => cue);
    },
  };
}

/** Reuse the entity animator's pose and IK goal blend for authored clips. */
export function blendClipPoses(from: ClipPose, to: ClipPose, amount: number): ClipPose {
  return blendPoses([[from, 1 - amount], [to, amount]]);
}
