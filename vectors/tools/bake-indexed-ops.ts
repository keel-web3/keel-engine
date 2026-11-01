// The TypeScript side of bake's indexed sprites, depth, stages, rays, soft bake and sway: what native/keel/test/vectors/bake_indexed_ops.cpp is held to.

import { OCCLUSION_LAYERS, SPRITE_DEPTH_GLSL, SwayInstances, anchorB, anchorPixel, boundsRect, cutWorld, decodeHeight, decodeTexel, designBounds, encodeHeight, encodeTexel, heightAt, layerOf, overlayShows, packSway, pickSprite, pixelPoint, pixelView, placeWorld, placedBounds, pointDepth, rayBox, rayCapsule, rayWedge, raycastWorld, rowB, slotWorld, softBake, softMask, spriteRect, spriteTexelAt, swayShiftPacked, swaySignalOf, texelDepth, trimIndexed, unpackSway, withFall, withStages, worldBounds, worldFloor } from "../../packages/bake/src/index.ts";
import type { BakeBox, BakeWorld, DepthAxis, PickSprite, PixelView } from "../../packages/bake/src/index.ts";
import { createHash } from "node:crypto";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op } from "./tokens.ts";

type R = () => number;
type T3 = [number, number, number];
const f64 = (a: ArrayLike<number>): Float64Array => Float64Array.from(a as number[]);
const v3 = (r: R, k: number): T3 => { const a = (r() - 0.5) * k, b = (r() - 0.5) * k, c = (r() - 0.5) * k; return [a, b, c]; };
const boxNums = (b: BakeBox): number[] => [...(b.c as number[]), ...(b.h as number[]), b.yaw ?? 0, b.mat ?? 0, b.lo ?? 0, b.skin ?? 0, ...(b.top ?? [9, 9]), b.kind === "wedge" ? 1 : 0];
const worldNums = (w: BakeWorld): number[] => [(w.boxes ?? []).length, ...(w.boxes ?? []).flatMap(boxNums), (w.wedges ?? []).length, ...(w.wedges ?? []).flatMap(boxNums), (w.capsules ?? []).length, ...(w.capsules ?? []).flatMap((c) => [...(c.a as number[]), ...(c.b as number[]), c.r, c.mat ?? 0])];

function design(text: string) {
  const world = JSON.parse(text) as BakeWorld;
  const b = worldBounds(world), height = Math.max(0.5, b[4]), radius = Math.max(0.3, Math.max(-b[0], b[3], -b[2], b[5]));
  return { key: "thing", clips: [{ name: "idle", frames: 2 }, { name: "walk", frames: 3 }], height, radius, pose: (clip: string, frame: number): BakeWorld => (clip === "idle" && frame === 0 ? world : placeWorld(world, [0, frame * 0.05, 0], 0, 1)) };
}
function view(r: R): PixelView {
  const center = v3(r, 20), yaw = r() * 7, pitch = 0.2 + r() * 1.2, pixelsPerMetre = 2 + r() * 40, width = 64 + Math.floor(r() * 400), height = 64 + Math.floor(r() * 300);
  return pixelView({ center, yaw, pitch, pixelsPerMetre, width, height });
}
const AXES: DepthAxis[] = ["view", "ground"];

export const BAKE_INDEXED_OPS: Record<string, Op> = {
  "indexed.codec": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const t = r() * 5000 - 50, slot = Math.floor(r() * 32), edge = r() < 0.5, behind = r() < 0.5, shade = r() * 300 - 20, tu = r() * 300 - 20, tv = r() * 300 - 20, h = encodeHeight(t);
      out.push(h, decodeHeight(h), decodeHeight(Math.floor(r() * 3)), ...encodeTexel({ slot, edge, behind, shade, u: tu, v: tv }));
      const a = Math.floor(r() * 256), b = Math.floor(r() * 256), c = Math.floor(r() * 256), e = Math.floor(r() * 256), x = decodeTexel(a, b, c, e);
      if (x) out.push(x.slot, x.edge ? 1 : 0, x.behind ? 1 : 0, x.shade, x.u, x.v); else out.push(-1);
    }
    return [sha(f64(out))];
  },
  "indexed.trim": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const srcW = 16 + Math.floor(r() * 32), srcH = 16 + Math.floor(r() * 32), src = new Uint8Array(srcW * srcH * 4), heights = new Uint8Array(srcW * srcH * 4);
      const sx = Math.floor(r() * 8), sy = Math.floor(r() * 8), w = 4 + Math.floor(r() * (srcW - 12)), h = 4 + Math.floor(r() * (srcH - 12)), dots = Math.floor(r() * 30), top = r() < 0.5, withH = r() < 0.5, ox = Math.floor(r() * 30), oy = Math.floor(r() * 30);
      for (let k = 0; k < dots; k += 1) {
        const x = sx + Math.floor(r() * w), y = sy + Math.floor(r() * h), o = (y * srcW + x) * 4;
        src[o] = Math.floor(r() * 256); src[o + 1] = Math.floor(r() * 256); src[o + 2] = Math.floor(r() * 256); src[o + 3] = Math.floor(r() * 256);
        heights[o] = Math.floor(r() * 256); heights[o + 1] = Math.floor(r() * 256);
      }
      const t = trimIndexed("t", src, srcW, sx, sy, w, h, ox, oy, top, withH ? heights : null);
      out.push(u(t.w), u(t.h), d(t.ax), d(t.ay), sha(t.rgba), t.heights ? sha(t.heights) : s("-"));
    }
    return out;
  },
  "indexed.slot-world": ([world]) => [sha(f64(worldNums(slotWorld(JSON.parse(sOf(world!))))))],
  "depth.view": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const v = view(r), p = v3(r, 40), row = r() * v.height, y = r() * 6, px = r() * v.width, yaw = r() * 7;
      for (const axis of AXES) out.push(pointDepth(v, p, axis), texelDepth(v, p, row, y, axis), texelDepth(v, p, row, y, axis, 0.25));
      out.push(anchorB(v, p), rowB(v, row), ...pixelPoint(v, px, row, y), ...anchorPixel(v, p));
      const lo = v3(r, 4), b = [lo[0], lo[1], lo[2], lo[0] + r() * 3, lo[1] + r() * 3, lo[2] + r() * 3] as [number, number, number, number, number, number];
      out.push(...placedBounds(b, p), ...placedBounds(b, p, yaw), ...boundsRect(v, b));
    }
    return [sha(f64(out))];
  },
  "depth.pick": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const v = view(r), n = 1 + Math.floor(r() * 5), list: PickSprite[] = [];
      for (let k = 0; k < n; k += 1) {
        const w = 4 + Math.floor(r() * 16), h = 4 + Math.floor(r() * 16), at = [v.center[0] + (r() - 0.5) * 2, 0, v.center[2] + (r() - 0.5) * 2] as T3, ax = Math.floor(r() * w), ay = Math.floor(r() * h), withH = r() < 0.5, indexed = r() < 0.7, scale = r() < 0.5 ? 1 : 0.5 + r() * 2;
        const rgba = new Uint8Array(w * h * 4), heights = new Uint8Array(w * h * 2);
        for (let q = 0; q < rgba.length; q += 1) rgba[q] = Math.floor(r() * 256);
        for (let q = 0; q < heights.length; q += 1) heights[q] = Math.floor(r() * 16);
        list.push({ at, w, h, ax, ay, rgba, ...(withH ? { heights } : {}), indexed, scale });
        out.push(...spriteRect(v, list[k]!));
      }
      for (let q = 0; q < 30; q += 1) {
        const px = v.width / 2 + (r() - 0.5) * 60, py = v.height / 2 + (r() - 0.5) * 60, axis = AXES[Math.floor(r() * 2)]!, limit = r() * 4 - 2;
        const t = spriteTexelAt(v, list[0]!, Math.floor(px), Math.floor(py), axis);
        if (t) out.push(t.tx, t.ty, t.y, t.depth); else out.push(-1);
        out.push(pickSprite(v, list, px, py, { axis }), pickSprite(v, list, px, py, { axis, hiddenBy: (x) => x > limit }));
      }
    }
    return [sha(f64(out))];
  },
  "depth.layers": () => [s(OCCLUSION_LAYERS.map((l) => `${l.name}|${l.test}|${l.write}|${l.sort}`).join(";")), s(layerOf("through").test), u(overlayShows(0) ? 1 : 0), u(overlayShows(0, { selected: true }) ? 1 : 0), u(overlayShows(0, { own: true }) ? 1 : 0), u(overlayShows(2) ? 1 : 0), s(SPRITE_DEPTH_GLSL)],
  "stage.world": ([world]) => {
    const w = JSON.parse(sOf(world!)) as BakeWorld;
    return [d(worldFloor(w)), sha(f64(worldBounds(w))), sha(f64(designBounds(w))), ...[-1, 0, 0.3, 0.8, 5].map((c) => sha(f64(worldNums(cutWorld(w, c)))))];
  },
  "stage.fall": ([world, options]) => {
    const src = design(sOf(world!)), f = withFall(src, JSON.parse(sOf(options!))), clip = f.clips[f.clips.length - 1]!, out: string[] = [s(f.key), s(clip.name), u(clip.frames), d(f.radius), u(f.clips.length)];
    for (let i = -1; i <= clip.frames; i += 1) out.push(sha(f64(worldNums(f.pose(clip.name, i)))));
    out.push(sha(f64(worldNums(f.pose("walk", 1)))));
    return out;
  },
  "stage.stages": ([world, options]) => {
    const src = design(sOf(world!)), f = withStages(src, JSON.parse(sOf(options!))), clip = f.clips[f.clips.length - 1]!, out: string[] = [s(f.key), s(clip.name), u(clip.frames), d(f.radius)];
    for (let i = -1; i <= clip.frames; i += 1) out.push(sha(f64(worldNums(f.pose(clip.name, i)))));
    return out;
  },
  "ray.world": ([world, seed, count]) => {
    const w = JSON.parse(sOf(world!)) as BakeWorld, r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const o = v3(r, 8), a = v3(r, 2), l = Math.hypot(a[0], a[1], a[2]) || 1, dir: T3 = [a[0] / l, a[1] / l, a[2] / l];
      out.push(raycastWorld(w, o, dir));
      for (const b of w.boxes ?? []) out.push(rayBox(b, o, dir));
      for (const b of w.wedges ?? []) out.push(rayWedge(b, o, dir));
      for (const c of w.capsules ?? []) out.push(rayCapsule(c.a, c.b, c.r, o, dir));
    }
    return [sha(f64(out)), sha(f64(worldNums(placeWorld(w, [1, 2, 3], 0.7, 1.5)))), sha(f64(worldNums(placeWorld(w, [0, 0, 0]))))];
  },
  "bake.host.soft": ([world, seed, count]) => {
    const src = design(sOf(world!)), r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const clip = r() < 0.5 ? "idle" : "walk", frame = Math.floor(r() * 2), angle = r() * 7, pixelsPerMetre = 4 + r() * 16, pitch = 0.2 + r() * 1.1, t = softBake(src, { key: "k", clip, frame, angle, pixelsPerMetre, pitch });
      out.push(u(t.w), u(t.h), d(t.ax), d(t.ay), sha(t.rgba));
      const direction = Math.floor(r() * 8), m = softMask(src, clip, frame, { pixelsPerMetre, pitch, direction });
      out.push(u(m.w), u(m.h), d(m.ax), d(m.ay), sha(m.solid), sha(m.slots));
    }
    return [s(createHash("sha256").update(out.join(" ")).digest("hex"))];
  },
  "bake.host.sway": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [], inst = new SwayInstances(8);
    for (let i = 0; i < uOf(count!); i += 1) {
      const sw = { amp: r() * 2, hz: r() * 5, bend: r() * 5, from: r() * 3 }, height = r() < 0.05 ? 0 : r() * 90, k = 1 + r() * 40, p = packSway(sw, height, k), x = unpackSway(p), t = r() * 40, phase = r() * 3, row = r() * 100, gust = r() * 2, lean = r() * 8 - 4;
      out.push(p, x.ampPx, x.from, x.bend, x.hz, swaySignalOf(t, x.hz, phase), swayShiftPacked(row, height, p, t, phase), swayShiftPacked(row, height, p, t, phase, gust, lean));
      out.push(inst.push(row, t, phase, 1, 2, 3, 4, 5, 6, 7, 8, gust, lean, p, height) ? 1 : 0);
      if (i % 11 === 10) inst.clear();
    }
    return [sha(f64(out)), sha(inst.data)];
  },
};
