// The TypeScript side of bake's sprite stream: what native/keel/test/vectors/bake_stream_ops.cpp is held to.

import { createSpriteStream, inferTier } from "../../packages/bake/src/index.ts";
import type { BakeTier, BakedSprite, StreamDesign, TierSettings } from "../../packages/bake/src/index.ts";
import { createHash } from "node:crypto";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op } from "./tokens.ts";

const TIERS: BakeTier[] = ["main", "foreground", "background"];
const KINDS = ["entity", "attribute", "prop", "ambient"] as const;
type R = () => number;
const int = (r: R, n: number): number => Math.floor(r() * n);

function design(r: R, i: number): StreamDesign {
  const clips: { name: string; frames: number }[] = [], n = 1 + int(r, 3);
  for (let c = 0; c < n; c += 1) { const frames = 1 + int(r, 5); clips.push({ name: `c${c}`, frames }); }
  const height = 0.5 + r() * 2.5, radius = 0.2 + r() * 0.8, symmetric = r() < 0.3, t = int(r, 5), w = r(), hasW = r() < 0.5, hasUp = r() < 0.3, up = 1 + r() * 3, hasMax = r() < 0.3, max = 6 + r() * 30, hasHints = r() < 0.5, player = r() < 0.2, count = 1 + int(r, 3), kind = KINDS[int(r, 4)]!;
  return { spec: { key: `d${i}`, clips, height, radius, symmetric }, ...(t < 3 ? { tier: TIERS[t]! } : {}), ...(hasW ? { weight: w } : {}), ...(hasUp ? { upscale: up } : {}), ...(hasMax ? { maxScale: max } : {}), ...(hasHints ? { hints: { player, count, kind } } : {}) };
}

export const BAKE_STREAM_OPS: Record<string, Op> = {
  "stream.tier": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const x = design(r, i), mode = int(r, 4), value = r() * 3 - 1, name = TIERS[int(r, 3)]!, nan = r() < 0.2;
      const settings: TierSettings | undefined = mode === 0 ? undefined : { get: (k) => (k === "bake.tier" ? (mode === 3 ? "nope" : name) : nan ? Number.NaN : value), ...(mode === 2 ? { locked: () => true } : {}) };
      const t = inferTier(x, settings);
      out.push(t.tier, d(t.weight), t.from);
    }
    return [s(createHash("sha256").update(out.join(" ")).digest("hex"))];
  },
  "stream.play": ([seed, steps, memory, pageSize]) => {
    const r = drawer(uOf(seed!)), n = 3 + int(r, 6), designs: StreamDesign[] = [];
    for (let i = 0; i < n; i += 1) designs.push(design(r, i));
    const ladder = [8, 12, 16, 24, 32], log: string[] = [];
    const stream = createSpriteStream({ designs, ladder, directions: r() < 0.5 ? 8 : 4, pitch: 0.6, style: (spec, k) => `${spec.key}:${k}`, dwell: 90, memory: uOf(memory!), pageSize: uOf(pageSize!), onPages: (a, b) => { log.push(`p${a},${b}`); }, onWrite: (q, _rgba, heights) => { log.push(`w${q.page},${q.x},${q.y},${q.w},${q.h},${heights ? 1 : 0}`); } });
    let now = 0;
    stream.setScale(ladder[int(r, 5)]!, now);
    const push = (): void => {
      const t = stream.stats();
      log.push([d(t.view), d(t.target), d(t.pending), u(t.slots), Object.entries(t.baked).map(([k, v]) => `${k}=${v}`).join(","), u(t.inFlight), u(t.queued), u(t.visibleMissing), u(t.pages), d(t.bytes), d(t.used), u(t.evictions), u(t.full ? 1 : 0), u(t.preload.done), u(t.preload.total), u(stream.backlog), u(stream.missingVisible)].join(" "));
      log.push(sha(stream.lut), sha(stream.exact));
    };
    for (let i = 0; i < uOf(steps!); i += 1) {
      now += 16 + r() * 60;
      if (r() < 0.08) stream.setScale(ladder[int(r, 5)]!, now);
      stream.begin(now);
      const marks = int(r, 12);
      for (let k = 0; k < marks; k += 1) { const q = int(r, stream.slots); stream.seen[q] = stream.stamp; const q2 = int(r, stream.slots); stream.near[q2] = stream.stamp; }
      stream.update(now);
      if (r() < 0.05) { const m = int(r, 3), f = r() < 0.5, vis = r() < 0.5, ne = r() < 0.5, vc = r() < 0.5, cl = r() < 0.5; log.push(u(stream.preload({ full: m === 0 ? [] : m === 1 ? ["main"] : ["main", "foreground"], designs: vis ? "visible" : "all", frames: f ? "all" : "first", scales: ne ? "neighbours" : "start", visibleClips: vc, clips: cl ? ["c1"] : "all" }))); }
      const mr = r() < 0.3 ? 8 : undefined, wait = int(r, 7), jobs = stream.take(wait, mr);
      log.push(u(stream.waiting(mr)));
      for (const j of jobs) {
        log.push(`${j.key}|${j.design}|${j.clip}|${j.frame}|${j.direction}|${d(j.angle)}|${j.w}|${j.h}|${d(j.pixelsPerMetre)}|${j.style}|${j.slot}|${j.rank}|${stream.wanted(j) ? 1 : 0}`);
        const a = r();
        if (a < 0.1) { stream.cancel(j); continue; }
        const w = 3 + int(r, 40), h = 3 + int(r, 40), ax = r() * w, ay = r() * h, heights = r() < 0.3;
        const sprite: BakedSprite = { key: j.key, w, h, ax, ay, rgba: new Uint8Array(0), ...(heights ? { heights: new Uint8Array(0) } : {}) };
        log.push(u(stream.put(j, sprite) ? 1 : 0));
      }
      if (i % 7 === 0) { log.push(u(stream.resolve() ? 1 : 0)); push(); }
      if (i % 13 === 0) { const q = int(r, stream.slots), k = ladder[int(r, 5)]!; log.push(u(stream.has(q, k) ? 1 : 0)); }
    }
    push();
    for (let i = 0; i < n; i += 1) { const t = stream.tierOf(i); log.push(`${stream.base[i]}|${stream.clipBase(i, 0)}|${stream.directions(i)}|${stream.slotOf(i, 0, 0, 0)}|${t.tier}`); }
    return [s(createHash("sha256").update(log.join("\n")).digest("hex"))];
  },
  "stream.ladder": ([text]) => {
    try { createSpriteStream({ designs: [], ladder: JSON.parse(sOf(text!)) }); return [u(1)]; } catch { return [u(0)]; }
  },
};
