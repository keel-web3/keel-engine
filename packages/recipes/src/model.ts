// A shape model (keel-shapes@1): a thing made of named parts, each a shapes node (a catalog shape, a boolean over
// shapes, low-poly or smooth), hung from its parent at a joint, mirrored or repeated, coloured, and moved by keyed
// tracks. Enough for an item, a prop, a creature and its walk. A part's frame is its parent's, then its mirror and
// repeat, then its joint: moved to `at`, turned by `turn` (degrees: round y, then x, then z, as an editor's handles
// do), sized by `scale`. Its node is drawn in that frame. The model faces +z, with y up.

import { boundsOf, checkNode, meshOf } from "@keel-engine/shapes";
import type { MeshData, Node, Quat, V3 } from "@keel-engine/shapes";
import type { Mat4 } from "./mat.ts";
import { axisAngle, compose, identity, mirrorX, multiply, point } from "./mat.ts";

export const MODEL_FORMAT = "keel-shapes@1" as const;
export const MODEL_LIMITS = Object.freeze({ parts: 256, copies: 64, instances: 4096, animations: 32, tracks: 256, keys: 256 });
export const CHANNELS = ["turn.x", "turn.y", "turn.z", "at.x", "at.y", "at.z", "scale"] as const;
export type Channel = (typeof CHANNELS)[number];

/** Degrees round each axis, applied y, then x, then z. */
export interface Turn { readonly x?: number; readonly y?: number; readonly z?: number }

export interface ModelPart {
  /** Lowercase, unique: what a parent, a track or a view's description calls it. */
  readonly name: string;
  readonly node: Node;
  /** A part listed before this one; left out, the part hangs from the model's origin. */
  readonly parent?: string;
  /** The joint: where the part's frame stands in its parent's, metres. */
  readonly at?: V3;
  readonly turn?: Turn;
  readonly scale?: number;
  /** #rrggbb. Default: the parent's, or a warm grey. */
  readonly colour?: string;
  /** A second copy mirrored across the parent's x = 0 (a left arm from a right one); its children follow it. */
  readonly mirror?: "x";
  /** Copies: the k-th moved by step * k and turned by yaw * k degrees round the parent's y (legs down a body, petals round a stem). */
  readonly repeat?: { readonly count: number; readonly step?: V3; readonly yaw?: number };
}

export interface ModelTrack {
  readonly part: string;
  /** turn.* adds degrees to the part's turn, at.* adds metres to its joint, scale multiplies its size. */
  readonly channel: Channel;
  /** [seconds, value], in time order, within the animation's length. */
  readonly keys: readonly (readonly [number, number])[];
  /** Between keys: smooth (eased, the default) or linear. */
  readonly ease?: "smooth" | "linear";
  /** Seconds later for each repeat copy (a wave down a row of legs). */
  readonly phase?: number;
  /** Seconds later for the mirrored copy (half the length: left and right legs alternate). */
  readonly mirrorPhase?: number;
}
export interface ModelAnimation {
  readonly name: string;
  /** Seconds. */
  readonly length: number;
  /** Wraps round (the default), or holds its last pose. */
  readonly loop?: boolean;
  readonly tracks: readonly ModelTrack[];
}

export interface ShapeModel {
  readonly format: typeof MODEL_FORMAT;
  readonly id: string;
  readonly title: string;
  readonly parts: readonly ModelPart[];
  readonly animations?: readonly ModelAnimation[];
}

export interface RecipeError { readonly path: string; readonly message: string }

// ---------------------------------------------------------------- checking

const NAME = /^[a-z][a-z0-9-]{0,47}$/;
const HEX = /^#[0-9a-fA-F]{6}$/;
const isObject = (v: unknown): v is Record<string, unknown> => typeof v === "object" && v !== null && !Array.isArray(v);
const finite = (v: unknown): v is number => typeof v === "number" && Number.isFinite(v);
const vector = (v: unknown): boolean => Array.isArray(v) && v.length === 3 && v.every(finite);
function strict(o: Record<string, unknown>, keys: readonly string[], path: string, fail: (p: string, m: string) => void): void {
  for (const k of Object.keys(o)) if (!keys.includes(k)) fail(`${path}.${k}`, `Unknown field; this takes ${keys.join(", ")}`);
}

/** Every problem with a model, each with its path; none means it builds. */
export function checkModel(input: unknown): RecipeError[] {
  const errors: RecipeError[] = [];
  const fail = (path: string, message: string): void => { errors.push({ path, message }); };
  if (!isObject(input)) return [{ path: "", message: `A model is an object: { format: "${MODEL_FORMAT}", id, title, parts, animations? }` }];
  strict(input, ["format", "id", "title", "parts", "animations"], "", (p, m) => fail(p.slice(1), m));
  if (input.format !== MODEL_FORMAT) fail("format", `format is "${MODEL_FORMAT}"`);
  if (typeof input.id !== "string" || !NAME.test(input.id)) fail("id", "id is lowercase letters, digits and dashes, starting with a letter");
  if (typeof input.title !== "string" || !input.title.trim()) fail("title", "title is a readable name");
  if (!Array.isArray(input.parts) || !input.parts.length) {
    fail("parts", "parts is a list of one or more parts");
    return errors;
  }
  if (input.parts.length > MODEL_LIMITS.parts) fail("parts", `At most ${String(MODEL_LIMITS.parts)} parts`);
  const seen = new Map<string, number>(), copies = new Map<string, number>();
  input.parts.forEach((part: unknown, i) => {
    const path = `parts[${String(i)}]`;
    if (!isObject(part)) return fail(path, "A part is { name, node, parent?, at?, turn?, scale?, colour?, mirror?, repeat? }");
    strict(part, ["name", "node", "parent", "at", "turn", "scale", "colour", "mirror", "repeat"], path, fail);
    const name = part.name;
    if (typeof name !== "string" || !NAME.test(name)) fail(`${path}.name`, "name is lowercase letters, digits and dashes, starting with a letter");
    else if (seen.has(name)) fail(`${path}.name`, `"${name}" is already parts[${String(seen.get(name))}]`);
    let own = 1;
    if (part.parent !== undefined) {
      if (typeof part.parent !== "string" || !seen.has(part.parent)) fail(`${path}.parent`, `A parent is a part listed before this one${seen.size ? ` (${[...seen.keys()].join(", ")})` : " (none yet)"}`);
      else own = copies.get(part.parent) ?? 1;
    }
    errors.push(...checkNode(part.node, `${path}.node`));
    if (part.at !== undefined && !vector(part.at)) fail(`${path}.at`, "at is [x, y, z], metres in the parent's frame");
    if (part.turn !== undefined) checkTurn(part.turn, `${path}.turn`, fail);
    if (part.scale !== undefined && !(finite(part.scale) && part.scale > 0)) fail(`${path}.scale`, "scale is a number above 0");
    if (part.colour !== undefined && !(typeof part.colour === "string" && HEX.test(part.colour))) fail(`${path}.colour`, "colour is #rrggbb");
    if (part.mirror !== undefined && part.mirror !== "x") fail(`${path}.mirror`, 'mirror is "x" (across the parent\'s x = 0)');
    if (part.mirror === "x") own *= 2;
    if (part.repeat !== undefined) {
      const r = part.repeat;
      if (!isObject(r)) fail(`${path}.repeat`, "repeat is { count, step?, yaw? }");
      else {
        strict(r, ["count", "step", "yaw"], `${path}.repeat`, fail);
        if (!(Number.isInteger(r.count) && (r.count as number) >= 1 && (r.count as number) <= MODEL_LIMITS.copies)) fail(`${path}.repeat.count`, `count is a whole number, 1 to ${String(MODEL_LIMITS.copies)}`);
        else own *= r.count as number;
        if (r.step !== undefined && !vector(r.step)) fail(`${path}.repeat.step`, "step is [x, y, z], metres per copy");
        if (r.yaw !== undefined && !finite(r.yaw)) fail(`${path}.repeat.yaw`, "yaw is degrees per copy round the parent's y");
      }
    }
    if (typeof name === "string" && !seen.has(name)) {
      seen.set(name, i);
      copies.set(name, own);
    }
  });
  const total = [...copies.values()].reduce((s, n) => s + n, 0);
  if (total > MODEL_LIMITS.instances) fail("parts", `${String(total)} copies drawn in all; at most ${String(MODEL_LIMITS.instances)}`);

  if (input.animations !== undefined) {
    if (!Array.isArray(input.animations)) fail("animations", "animations is a list of { name, length, loop?, tracks }");
    else {
      if (input.animations.length > MODEL_LIMITS.animations) fail("animations", `At most ${String(MODEL_LIMITS.animations)} animations`);
      const names = new Set<string>();
      input.animations.forEach((a: unknown, i) => checkAnimation(a, `animations[${String(i)}]`, seen, names, fail));
    }
  }
  return errors;
}

function checkTurn(v: unknown, path: string, fail: (p: string, m: string) => void): void {
  if (!isObject(v)) return fail(path, "turn is { x?, y?, z? } in degrees");
  strict(v, ["x", "y", "z"], path, fail);
  for (const k of ["x", "y", "z"]) if (v[k] !== undefined && !finite(v[k])) fail(`${path}.${k}`, "degrees");
}

function checkAnimation(a: unknown, path: string, parts: ReadonlyMap<string, number>, names: Set<string>, fail: (p: string, m: string) => void): void {
  if (!isObject(a)) return fail(path, "An animation is { name, length, loop?, tracks }");
  strict(a, ["name", "length", "loop", "tracks"], path, fail);
  if (typeof a.name !== "string" || !NAME.test(a.name)) fail(`${path}.name`, "name is lowercase letters, digits and dashes");
  else if (names.has(a.name)) fail(`${path}.name`, `There is already an animation "${a.name}"`);
  else names.add(a.name);
  const length = finite(a.length) && a.length > 0 ? a.length : null;
  if (length === null) fail(`${path}.length`, "length is seconds, above 0");
  if (a.loop !== undefined && typeof a.loop !== "boolean") fail(`${path}.loop`, "loop is true or false");
  if (!Array.isArray(a.tracks) || !a.tracks.length) return fail(`${path}.tracks`, "tracks is a list of one or more tracks");
  if (a.tracks.length > MODEL_LIMITS.tracks) fail(`${path}.tracks`, `At most ${String(MODEL_LIMITS.tracks)} tracks`);
  a.tracks.forEach((t: unknown, i) => {
    const tp = `${path}.tracks[${String(i)}]`;
    if (!isObject(t)) return fail(tp, "A track is { part, channel, keys, ease?, phase?, mirrorPhase? }");
    strict(t, ["part", "channel", "keys", "ease", "phase", "mirrorPhase"], tp, fail);
    if (typeof t.part !== "string" || !parts.has(t.part)) fail(`${tp}.part`, `No part "${String(t.part)}"; the parts are ${[...parts.keys()].join(", ")}`);
    if (!(CHANNELS as readonly unknown[]).includes(t.channel)) fail(`${tp}.channel`, `channel is one of ${CHANNELS.join(", ")}`);
    if (t.ease !== undefined && t.ease !== "smooth" && t.ease !== "linear") fail(`${tp}.ease`, 'ease is "smooth" or "linear"');
    for (const k of ["phase", "mirrorPhase"]) if (t[k] !== undefined && !finite(t[k])) fail(`${tp}.${k}`, "seconds");
    if (!Array.isArray(t.keys) || !t.keys.length) return fail(`${tp}.keys`, "keys is a list of [seconds, value]");
    if (t.keys.length > MODEL_LIMITS.keys) fail(`${tp}.keys`, `At most ${String(MODEL_LIMITS.keys)} keys`);
    let last = -Infinity;
    t.keys.forEach((k: unknown, j) => {
      const kp = `${tp}.keys[${String(j)}]`;
      if (!Array.isArray(k) || k.length !== 2 || !k.every(finite)) return fail(kp, "A key is [seconds, value]");
      const [time] = k as [number, number];
      if (time < last) fail(kp, "Keys go in time order");
      if (time < 0 || (length !== null && time > length)) fail(kp, `A key's time is 0 to the length (${String(length)})`);
      last = time;
    });
  });
}

// ---------------------------------------------------------------- posing

/** One drawn copy of a part: its frame in the model, and what to draw there. */
export interface Instance {
  /** The part, then its copy: "leg", "leg/2", "leg/2m", "foot/2m" (repeat index, m for the mirrored side). */
  readonly name: string;
  readonly part: string;
  readonly matrix: Mat4;
  readonly colour: string;
}

const DEFAULT_COLOUR = "#a89f94";
const RAD = Math.PI / 180;
const mul = (a: Quat, b: Quat): Quat => [
  a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
  a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
  a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
  a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2],
];
/** A turn in degrees, y then x then z. */
export const turnQuat = (t: Turn): Quat => mul(mul(axisAngle([0, 1, 0], (t.y ?? 0) * RAD), axisAngle([1, 0, 0], (t.x ?? 0) * RAD)), axisAngle([0, 0, 1], (t.z ?? 0) * RAD));

/** A track's value at a time (the keys wrap round a looping animation). */
export function sampleTrack(track: ModelTrack, t: number, length: number, loop: boolean): number {
  const keys = track.keys;
  if (keys.length === 1) return keys[0]![1];
  const time = loop ? ((t % length) + length) % length : Math.min(Math.max(t, 0), length);
  const ease = track.ease === "linear" ? (u: number): number => u : (u: number): number => u * u * (3 - 2 * u);
  const first = keys[0]!, last = keys[keys.length - 1]!;
  if (time <= first[0] || time >= last[0]) {
    if (!loop) return time <= first[0] ? first[1] : last[1];
    // (Round the wrap: from the last key to the first, one length on.)
    const span = first[0] + length - last[0], into = time >= last[0] ? time - last[0] : time + length - last[0];
    return span > 0 ? last[1] + (first[1] - last[1]) * ease(into / span) : first[1];
  }
  let i = 1;
  while (keys[i]![0] < time) i += 1;
  const a = keys[i - 1]!, b = keys[i]!;
  return b[0] > a[0] ? a[1] + (b[1] - a[1]) * ease((time - a[0]) / (b[0] - a[0])) : b[1];
}

/** The model's copies at a time in an animation (or at rest): every part, every repeat and mirror. */
export function poseModel(model: ShapeModel, animation?: string, t = 0): Instance[] {
  const anim = animation === undefined ? undefined : model.animations?.find((a) => a.name === animation);
  if (animation !== undefined && !anim) throw new RangeError(`No animation "${animation}"; the model has ${(model.animations ?? []).map((a) => a.name).join(", ") || "none"}`);
  const tracks = new Map<string, ModelTrack[]>();
  for (const tr of anim?.tracks ?? []) tracks.set(tr.part, [...(tracks.get(tr.part) ?? []), tr]);

  interface Copy { readonly matrix: Mat4; readonly key: string; readonly index: number; readonly mirrored: boolean; readonly colour: string }
  const placed = new Map<string, Copy[]>(), out: Instance[] = [];
  for (const part of model.parts) {
    const parents: Copy[] = part.parent ? placed.get(part.parent)! : [{ matrix: identity(), key: "", index: 0, mirrored: false, colour: DEFAULT_COLOUR }];
    const mine: Copy[] = [];
    for (const parent of parents) {
      const count = part.repeat?.count ?? 1;
      for (const side of part.mirror === "x" ? [false, true] : [false]) for (let k = 0; k < count; k += 1) {
        const index = count > 1 ? k : parent.index, mirrored = side || parent.mirrored;
        // (The part's joint and turn, plus what its tracks add at this copy's time.)
        const turn = { x: part.turn?.x ?? 0, y: part.turn?.y ?? 0, z: part.turn?.z ?? 0 }, at = [...(part.at ?? [0, 0, 0])];
        let scale = part.scale ?? 1;
        for (const tr of tracks.get(part.name) ?? []) {
          const v = sampleTrack(tr, t - (tr.phase ?? 0) * index - (mirrored ? tr.mirrorPhase ?? 0 : 0), anim!.length, anim!.loop ?? true);
          const [kind, axis] = tr.channel.split(".") as ["turn" | "at" | "scale", "x" | "y" | "z" | undefined];
          if (kind === "turn") turn[axis!] += v;
          else if (kind === "at") at["xyz".indexOf(axis!)]! += v;
          else scale *= v;
        }
        let frame = parent.matrix;
        if (side) frame = multiply(frame, mirrorX());
        if (count > 1) frame = multiply(frame, compose((part.repeat?.step ?? [0, 0, 0]).map((s) => s * k), axisAngle([0, 1, 0], (part.repeat?.yaw ?? 0) * k * RAD)));
        frame = multiply(frame, compose(at, turnQuat(turn), scale));
        const key = [parent.key, `${count > 1 ? String(k) : ""}${side ? "m" : ""}`].filter(Boolean).join("");
        const copy: Copy = { matrix: frame, key, index, mirrored, colour: part.colour ?? parent.colour };
        mine.push(copy);
        out.push({ name: key ? `${part.name}/${key}` : part.name, part: part.name, matrix: frame, colour: copy.colour });
      }
    }
    placed.set(part.name, mine);
  }
  return out;
}

/** Each part's mesh, in its own frame (copies share it). */
export function modelMeshes(model: ShapeModel, detail = 3): Map<string, MeshData> {
  return new Map(model.parts.map((p) => [p.name, meshOf(p.node, { detail })]));
}

/** The box round a pose, in the model's frame. */
export function poseBounds(model: ShapeModel, pose: readonly Instance[]): { min: V3; max: V3 } {
  const local = new Map(model.parts.map((p) => [p.name, boundsOf(p.node)]));
  const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
  for (const inst of pose) {
    const b = local.get(inst.part)!;
    for (let c = 0; c < 8; c += 1) {
      const p = point(inst.matrix, [c & 1 ? b.max[0] : b.min[0], c & 2 ? b.max[1] : b.min[1], c & 4 ? b.max[2] : b.min[2]]);
      for (let i = 0; i < 3; i += 1) {
        min[i] = Math.min(min[i]!, p[i]!);
        max[i] = Math.max(max[i]!, p[i]!);
      }
    }
  }
  return { min: min as unknown as V3, max: max as unknown as V3 };
}
