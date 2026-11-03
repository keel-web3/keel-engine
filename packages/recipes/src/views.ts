// Views: where to stand to look at something. A view is named for the side of the thing it shows, which faces +z
// with y up (so its left side is +x): front, back, left, right, top, bottom, the three-quarter views, "turntable:N"
// for N views round it, or any { yaw, pitch } in degrees. viewCamera frames a box from a view so all of it fits.

import type { V3 } from "@keel-engine/shapes";

export interface ViewAngles {
  readonly name: string;
  /** Degrees round y from the front (+z) toward the left side (+x). */
  readonly yaw: number;
  /** Degrees above the horizon (90: from straight above). */
  readonly pitch: number;
}
export type View = string | { readonly name?: string; readonly yaw: number; readonly pitch?: number };

export const NAMED_VIEWS: Readonly<Record<string, readonly [yaw: number, pitch: number, about: string]>> = Object.freeze({
  front: [0, 0, "straight at its front"],
  back: [180, 0, "straight at its back"],
  left: [90, 0, "its left side (+x)"],
  right: [-90, 0, "its right side (-x)"],
  top: [0, 90, "from straight above, its front at the bottom of the frame"],
  bottom: [0, -90, "from straight below, its front at the top of the frame"],
  "three-quarter": [35, 22, "front and left, from a little above: the usual hero view"],
  "three-quarter-right": [-35, 22, "front and right, from a little above"],
  "three-quarter-back": [215, 22, "back and left, from a little above"],
  low: [20, -12, "front, from below its middle: how a small thing sees a big one"],
});

/** The usual set: what an agent should look at before calling a thing done. */
export const DEFAULT_VIEWS: readonly string[] = ["front", "left", "back", "top", "three-quarter", "three-quarter-back"];

/** Views as angles: names looked up, "turntable:N" spread round at a slight pitch. Unknown names are a RangeError. */
export function viewAngles(views: readonly View[]): ViewAngles[] {
  return views.flatMap((v): ViewAngles[] => {
    if (typeof v !== "string") return [{ name: v.name ?? `yaw ${String(v.yaw)}, pitch ${String(v.pitch ?? 0)}`, yaw: v.yaw, pitch: v.pitch ?? 0 }];
    const spin = /^turntable(?::(\d+))?$/.exec(v);
    if (spin) {
      const n = Math.max(1, Math.min(36, Number(spin[1] ?? 8)));
      return Array.from({ length: n }, (_, i) => ({ name: `turntable ${String(i + 1)}/${String(n)}`, yaw: (360 * i) / n, pitch: 15 }));
    }
    const named = NAMED_VIEWS[v];
    if (!named) throw new RangeError(`Unknown view "${v}"; the views are ${Object.keys(NAMED_VIEWS).join(", ")}, turntable:N, or { yaw, pitch }`);
    return [{ name: v, yaw: named[0], pitch: named[1] }];
  });
}

export interface ViewCamera {
  readonly position: V3;
  readonly target: V3;
  readonly up: V3;
  /** Vertical field of view, degrees. */
  readonly fov: number;
  readonly near: number;
  readonly far: number;
}

/** Where a camera stands to see a box from a view: its whole bounding sphere inside the frame, with `margin` to spare. */
export function viewCamera(view: ViewAngles, bounds: { readonly min: readonly number[]; readonly max: readonly number[] }, { fov = 30, aspect = 1, margin = 1.08 } = {}): ViewCamera {
  const target = [0, 1, 2].map((i) => (bounds.min[i]! + bounds.max[i]!) / 2) as unknown as V3;
  const radius = Math.max(1e-3, Math.hypot(...[0, 1, 2].map((i) => bounds.max[i]! - bounds.min[i]!)) / 2);
  const v = (fov * Math.PI) / 180, h = 2 * Math.atan(Math.tan(v / 2) * aspect);
  const distance = (radius * margin) / Math.sin(Math.min(v, h) / 2);
  const yaw = (view.yaw * Math.PI) / 180, pitch = (Math.max(-90, Math.min(90, view.pitch)) * Math.PI) / 180;
  const dir: V3 = [Math.sin(yaw) * Math.cos(pitch), Math.sin(pitch), Math.cos(yaw) * Math.cos(pitch)];
  // (Straight above or below, "up" on screen is toward the back or the front, turned with the yaw.)
  const up: V3 = Math.abs(Math.cos(pitch)) < 1e-6 ? [-Math.sin(yaw) * Math.sign(pitch), 0, -Math.cos(yaw) * Math.sign(pitch)] : [0, 1, 0];
  return {
    position: [target[0] + dir[0] * distance, target[1] + dir[1] * distance, target[2] + dir[2] * distance],
    target, up, fov, near: Math.max(1e-3, distance - radius * 1.5), far: distance + radius * 1.5,
  };
}
