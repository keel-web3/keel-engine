// The TypeScript side of bake's shapes (what needs no rig) and portraits: what native/keel/test/vectors/bake_portrait_ops.cpp is held to.

import { ACTION_BAKE_CLIPS, BODY_SLOTS, ENTITY_MATERIALS, HEAD_SLOTS, HUMANOID_BAKE_CLIPS, QUADRUPED_BAKE_CLIPS, WORN_ROLES, WORN_SLOT, attributeShape, contentHash, createPortraits, directionAxes, drawPortrait, entityPalette, frameOf, headOf, paintIndexed, portraitDistance, portraitMask, portraitPlan, slotOfPart, slotOfRole, socketClass, wornSlotOf } from "../../packages/bake/src/index.ts";
import type { BakeBox, LookTable, PortraitState, PortraitSubject } from "../../packages/bake/src/index.ts";
import { createHash } from "node:crypto";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op } from "./tokens.ts";

type R = () => number;
const int = (r: R, n: number): number => Math.floor(r() * n);
const f64 = (a: ArrayLike<number>): Float64Array => Float64Array.from(a as number[]);
const hash = (a: string[]): string => s(createHash("sha256").update(a.join(" ")).digest("hex"));

function tex(r: R): LookTable {
  const looks = new Uint32Array(4096 * 4), paints = new Uint32Array(16 * 8), palette = new Uint8Array(256 * 4);
  for (let i = 0; i < 64; i += 1) { const empty = r() < 0.1, p = 1 + int(r, 16); looks[i] = empty ? 0 : p; }
  for (let p = 0; p < 16; p += 1) {
    const base = int(r, 200), len = 1 + int(r, 8), fin = int(r, 5), kind = int(r, 8), freq = int(r, 16), ang = int(r, 16), width = int(r, 16), shift = int(r, 16), base2 = int(r, 200), len2 = int(r, 3) * 2;
    paints[p * 8] = base; paints[p * 8 + 1] = len | (fin << 8); paints[p * 8 + 2] = kind | (freq << 4) | (ang << 8) | (width << 12); paints[p * 8 + 3] = shift; paints[p * 8 + 4] = base2; paints[p * 8 + 5] = len2;
  }
  for (let i = 0; i < palette.length; i += 1) palette[i] = int(r, 256);
  return { version: 1, texture: () => ({ width: 4096, height: 1, data: looks }), paintTexture: () => ({ width: 16, height: 1, data: paints }), palette: () => ({ width: 256, height: 1, rgba: palette }) } as unknown as LookTable;
}
function sprite(r: R, w: number, h: number, plain: boolean): { w: number; h: number; rgba: Uint8Array } {
  const rgba = new Uint8Array(w * h * 4), cx = Math.floor(w / 2) + int(r, 5) - 2, top = 2 + int(r, 6), hw = 4 + int(r, 8), hh = 5 + int(r, 8), snout = r() < 0.5, eyes = int(r, 4), worn = r() < 0.3;
  for (let y = 0; y < h; y += 1) for (let x = 0; x < w; x += 1) {
    const g = int(r, 256), b = int(r, 256), a = int(r, 256), edge = r() < 0.1;
    let slot = -1;
    const dx = Math.abs(x - cx), dy = y - top;
    if (dy >= 0 && dy < hh && dx < hw) {
      slot = 0;
      if (snout && dy >= hh - 3 && dx < 4) slot = 1;
      if (eyes > 0 && dy === 2 && (dx === 2 || (eyes > 1 && dx === 3) || (eyes > 2 && dx === 4))) slot = 3;
      if (worn && dy < 3) slot = 30;
    } else if (y >= top + hh && dx < hw + 6 && y < h - 2) slot = 8 + (y % 3);
    const i = (y * w + x) * 4;
    if (plain) { rgba[i] = g; rgba[i + 1] = b; rgba[i + 2] = a; rgba[i + 3] = slot >= 0 ? 255 : 0; continue; }
    if (slot < 0) continue;
    rgba[i] = (slot + 1) | (edge ? 128 : 0); rgba[i + 1] = g; rgba[i + 2] = b; rgba[i + 3] = a;
  }
  return { w, h, rgba };
}
function subject(r: R, i: number): PortraitSubject {
  const kind = (["unit", "building", "prop"] as const)[int(r, 3)]!, frames = 1 + int(r, 6), symmetric = r() < 0.2, height = 0.6 + r() * 3, radius = 0.2 + r() * 1.5, hasHead = r() < 0.6, head = { c: [0, 1, 0] as [number, number, number], r: 0.1 + r() * 0.3 }, hero = r() < 0.3, quadruped = r() < 0.3, stage = r() < 0.4, sf = 1 + int(r, 3);
  return { kind, spec: { key: `sé${i}`, clips: [{ name: "idle", frames }, { name: "walk", frames: 2 }, { name: "up", frames: sf }], height, radius, symmetric }, ...(hasHead ? { head } : {}), hero, quadruped, ...(stage ? { stage: "up" } : {}) };
}

export const BAKE_PORTRAIT_OPS: Record<string, Op> = {
  "shape.slots": ([parts]) => {
    const out = [u(WORN_SLOT), s(BODY_SLOTS.join(",")), s(WORN_ROLES.join(",")), s(Object.entries(ENTITY_MATERIALS).map(([k, v]) => `${k}=${v}`).sort().join(","))];
    for (const p of JSON.parse(sOf(parts!)) as string[]) out.push(u(slotOfPart(p)), u(wornSlotOf(p as never)), u(slotOfRole(p as never)));
    const cl = (c: readonly { name: string; frames: number }[]): string => c.map((x) => `${x.name}:${x.frames}`).join(",");
    out.push(s(cl(HUMANOID_BAKE_CLIPS)), s(cl(QUADRUPED_BAKE_CLIPS)), s(cl(ACTION_BAKE_CLIPS("humanoid"))), s(cl(ACTION_BAKE_CLIPS("quadruped"))));
    return out;
  },
  "shape.hash": ([text]) => [s(contentHash(sOf(text!)))],
  "shape.maths": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const frames = 1 + int(r, 12), cycle = r() < 0.4 ? 0 : r() * 4, period = 0.2 + r() * 5, dist = r() * 100, time = r() * 100;
      out.push(frameOf({ name: "c", frames, loop: true, cycle, speed: 0, period }, dist, time));
      const dirs = 1 + int(r, 16), dir = int(r, dirs), pitch = r() * 1.5, a = directionAxes(dir, dirs, pitch);
      out.push(...a.right, ...a.up, ...a.forward);
    }
    return [sha(f64(out))];
  },
  "shape.socket": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const size: [number, number, number] = [r() < 0.1 ? 0 : r() * 2, r() * 2, r() * 2], at: [number, number, number] = [r() - 0.5, r() - 0.5, r() - 0.5], o: [number, number, number] = r() < 0.05 ? [0, 0, 0] : [r() - 0.5, r() - 0.5, r() - 0.5];
      const c = socketClass({ name: "head", size, at, out: o, pos: [1, 2, 3] } as never, "humanoid");
      out.push(s(c.key), ...(c.socket.size as number[]).map(d));
    }
    return [hash(out)];
  },
  "shape.attribute": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: string[] = [], roles = ["primary", "metal", "trim", "dark", "glow"];
    for (let i = 0; i < uOf(count!); i += 1) {
      const nc = int(r, 4), nb = int(r, 3), capsules: unknown[] = [], boxes: unknown[] = [];
      for (let k = 0; k < nc; k += 1) { const a = [r() - 0.5, r() - 0.5, r() - 0.5], b = [r() - 0.5, r() - 0.5, r() - 0.5], rad = r() * 0.3, hasRole = r() < 0.7, role = roles[int(r, 5)]!; capsules.push({ a, b, r: rad, ...(hasRole ? { role } : {}) }); }
      for (let k = 0; k < nb; k += 1) { const c = [r() - 0.5, r() - 0.5, r() - 0.5], h = [r() * 0.3, r() * 0.3, r() * 0.3], hasYaw = r() < 0.5, yaw = r() * 3, role = roles[int(r, 5)]!; boxes.push({ c, h, ...(hasYaw ? { yaw } : {}), role }); }
      const def = { id: `hat${i}`, slot: "head", build: () => ({ capsules, boxes }) };
      const a = attributeShape(def as never, { key: "k", socket: {} as never });
      const w = a.pose("still", 0), nums: number[] = [];
      for (const c of w.capsules ?? []) nums.push(...(c.a as number[]), ...(c.b as number[]), c.r, c.mat ?? 0);
      for (const b of w.boxes as BakeBox[]) nums.push(...(b.c as number[]), ...(b.h as number[]), b.yaw ?? 0, b.mat ?? 0);
      out.push(s(a.key), d(a.lift), d(a.height), d(a.radius), s(a.roles.join(",")), sha(f64(nums)));
    }
    return [hash(out)];
  },
  "bake.host.entity-palette": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    let ramps = "";
    for (let i = 0; i < uOf(count!); i += 1) {
      const c = (): [number, number, number] => { const L = r(), C = r() * 0.3, h = r() * 360; return [L, C, h]; };
      const dark = c(), fur = c(), furAlt = c(), cloth = c(), clothAlt = c(), accent = c(), blush = c(), hair = c(), n = 2 + int(r, 6);
      const p = entityPalette({ colours: { dark, fur, furAlt, cloth, clothAlt, accent, blush, hair } } as never, n);
      for (const x of p.palette.colours) out.push(...Array.from(x));
      ramps += Object.entries(p.palette.ramps).map(([k, v]) => `${k}${v[0]}.${v[1]}`).join() + p.materials.map((m) => `${m.ramp}${m.light ?? ""}`).join();
    }
    return [sha(f64(out)), s(ramps)];
  },
  "bake.host.portrait-paint": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const table = tex(r), w = 8 + int(r, 60), h = 8 + int(r, 60), plain = r() < 0.2, sp = sprite(r, w, h, plain), outline = int(r, 3), dither = r(), ox = int(r, 9), oy = int(r, 9), fin = new Uint8Array(w * h), look = plain ? -1 : 0;
      out.push(sha(paintIndexed(sp, look, table, { outline, dither, ox, oy, finishes: fin })), sha(fin));
    }
    return [hash(out)];
  },
  "bake.host.portrait-plan": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const su = subject(r, i), p = portraitPlan(su);
      out.push(d(p.k), d(p.pitch), u(p.dirs), s(p.views.join(",")), s(p.clip), s(p.frames.join(",")));
      for (const j of p.jobs) out.push(s(j.key), d(j.angle), u(j.w), u(j.h), u(j.frame), u(j.direction));
    }
    return [hash(out)];
  },
  "bake.host.portrait": ([seed, w, h]) => {
    const r = drawer(uOf(seed!)), table = tex(r), W = uOf(w!), H = uOf(h!), P = createPortraits(table, { w: W, h: H }), out: string[] = [];
    let previous: Uint32Array | null = null;
    for (let i = 0; i < 8; i += 1) {
      const su = subject(r, i);
      out.push(u(P.ready(su) ? 1 : 0), u(P.sheet(su, 0) ? 1 : 0));
      const jobs = P.need(su), again = P.need(su).length;
      P.forget(su);
      const back = P.need(su).length;
      out.push(u(jobs.length), u(again), u(back), u(P.offer({ key: "other" }, { w: 1, h: 1, rgba: new Uint8Array(4) }) ? 1 : 0));
      const plain = su.kind === "prop";
      for (const j of jobs) { const sw = 24 + int(r, 90), sh = 24 + int(r, 90); P.offer(j, sprite(r, sw, sh, plain)); }
      const look = plain ? -1 : 0, sheet = P.sheet(su, look)!;
      out.push(u(P.sheet(su, look) === sheet ? 1 : 0), s(sheet.key), u(sheet.dark), u(sheet.light), u(sheet.mean), u(sheet.seed), u(sheet.stages.length), sha(portraitMask(sheet)));
      for (const v of sheet.views) { out.push(...[...v.frames, ...v.closed].map((q) => sha(q))); for (const a of [v.eyes, v.mouth, v.lights, v.metal, v.visor, v.vents, v.body]) out.push(sha(a)); }
      for (const st of sheet.stages) out.push(sha(st));
      const px = new Uint32Array(W * H);
      for (let f = 0; f < 40; f += 1) {
        const t = r() * 30, sd = int(r, 1000), hasTalk = r() < 0.5, talk = r() * 1.2 - 0.2, hasFor = r() < 0.3, talkFor = 0.2 + r(), hp01 = r() < 0.3 ? 1 : r(), flash = r() < 0.7 ? 0 : r(), team: [number, number, number] = [int(r, 256), int(r, 256), int(r, 256)], working = r() < 0.5, stage = r() < 0.5 ? int(r, 5) - 1 : undefined;
        const state: PortraitState = { t, seed: sd, ...(hasTalk ? { talk } : {}), ...(hasFor ? { talkFor } : {}), hp01, flash, team, working, ...(stage !== undefined ? { stage } : {}) };
        drawPortrait(sheet, state, px);
        out.push(sha(px));
        if (previous && f % 13 === 0) { const shift = int(r, 3), mask = portraitMask(sheet); out.push(d(portraitDistance(px, previous, undefined, { shift, w: W })), d(portraitDistance(px, previous, { a: mask, b: mask }, { shift, w: W }))); }
        previous = px.slice();
      }
    }
    return [hash(out), s(HEAD_SLOTS.join(","))];
  },
  "bake.host.head-of": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const n = int(r, 6), caps: { a: number[]; b: number[]; r: number; mat: number }[] = [];
      for (let k = 0; k < n; k += 1) { const a = [r(), r(), r()], b = [r(), r(), r()], rad = r() * 0.2, mat = int(r, 32); caps.push({ a, b, r: rad, mat }); }
      const h = headOf({ capsules: () => caps });
      if (h) out.push(...h.c, h.r); else out.push(-1);
    }
    return [sha(f64(out))];
  },
};
