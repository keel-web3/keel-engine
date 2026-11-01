// The TypeScript side of bake's plans, atlases, queue, budget and cache: what native/keel/test/vectors/bake_store_ops.cpp is held to.

import { atlasOf, bakeCamera, bakeDistance, bakeSize, bakeStyleKey, createBakeQueue, createFrameBudget, createShelfAtlas, createSpriteCache, decodeBake, directionFor, encodeBake, keyColourFor, packAtlas, planBake, rectsOf, spriteBox, spriteKey, spritesOf, thinned, trimSprite } from "../../packages/bake/src/index.ts";
import type { BakedSprite, ShelfRect, SpriteJob } from "../../packages/bake/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

const f64 = (a: readonly number[]): Float64Array => new Float64Array(a);
const bytes = (r: () => number, n: number): Uint8Array => { const b = new Uint8Array(n); for (let i = 0; i < n; i += 1) b[i] = Math.floor(r() * 256); return b; };

/** A drawn sprite: some transparent-looking rows, sometimes heights. */
function sprite(r: () => number, key: string, withHeights: boolean): BakedSprite {
  const w = 1 + Math.floor(r() * 24), h = 1 + Math.floor(r() * 24), ax = Math.floor(r() * 40) - 8, ay = Math.floor(r() * 40) - 8, rgba = bytes(r, w * h * 4);
  return withHeights ? { key, w, h, ax, ay, rgba, heights: bytes(r, w * h * 2) } : { key, w, h, ax, ay, rgba };
}
const jobText = (j: SpriteJob): string => `${j.key}#${j.design}#${j.clip}#${j.frame}#${j.direction}#${d(j.angle)}#${j.w}#${j.h}#${d(j.pixelsPerMetre)}#${d(j.pitch)}#${j.style}`;
const pageBytes = (saved: ReturnType<ReturnType<typeof createSpriteCache>["save"]>): string[] => saved.pages.flatMap((p) => [u(p.width), u(p.height), sha(p.rgba), p.heights ? sha(p.heights) : s("-")]);

export const BAKE_STORE_OPS: Record<string, Op> = {
  "store.plan": ([designs, options]) => {
    const p = planBake(JSON.parse(sOf(designs!)), JSON.parse(sOf(options!)));
    return [s(p.sprites.map(jobText).join("\n")), s([...p.perDesign].map(([k, n]) => `${k}=${n}`).join(";"))];
  },
  "store.box": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const height = r() * 12, radius = r() * 6, k = 1 + r() * 96, pitch = r() * 1.4, b = spriteBox({ height, radius }, k, pitch);
      const yaw = (r() - 0.5) * 20, cam = (r() - 0.5) * 20, dirs = 1 + Math.floor(r() * 32);
      out.push(b.w, b.h, directionFor(yaw, cam, dirs));
    }
    return [sha(f64(out))];
  },
  "store.key": ([design, clip, frame, dir, dirs, k, pitch, style]) => [s(spriteKey(sOf(design!), sOf(clip!), uOf(frame!), uOf(dir!), uOf(dirs!), dOf(k!), dOf(pitch!), sOf(style!)))],
  "store.atlas": ([seed, count, size, pad, pow2, spread]) => {
    const r = drawer(uOf(seed!)), rects = Array.from({ length: uOf(count!) }, () => { const w = 1 + Math.floor(r() * uOf(spread!)), h = 1 + Math.floor(r() * uOf(spread!)); return { w, h }; });
    const a = packAtlas(rects, { size: uOf(size!), pad: uOf(pad!), pow2: uOf(pow2!) === 1 });
    return [sha(f64(a.places.flatMap((p) => [p.page, p.x, p.y]))), sha(f64(a.pages.flatMap((p) => [p.w, p.h]))), d(a.fill)];
  },
  "store.shelf": ([seed, count, size, pages, pad]) => {
    const r = drawer(uOf(seed!)), a = createShelfAtlas({ size: uOf(size!), pages: uOf(pages!), pad: uOf(pad!) }), held: ShelfRect[] = [], out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const pick = r(), w = 1 + Math.floor(r() * 60), h = 1 + Math.floor(r() * 60), at = r();
      if (pick < 0.55) {
        out.push(a.fits(w, h) ? 1 : 0);
        const got = a.alloc(w, h);
        if (got) { held.push(got); out.push(got.page, got.x, got.y, got.w, got.h); } else out.push(-1);
      } else if (held.length) {
        const [gone] = held.splice(Math.floor(at * held.length), 1);
        a.free(gone!);
      }
      if (pick > 0.995) { a.clear(); held.length = 0; }
      out.push(a.pages, a.bytes, a.used);
    }
    return [sha(f64(out))];
  },
  "store.queue": ([seed, count]) => {
    const r = drawer(uOf(seed!)), q = createBakeQueue<SpriteJob>(), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const pick = r(), design = `d${Math.floor(r() * 6)}`, a = Math.floor(r() * 12), n = Math.floor(r() * 5), prio = Math.floor(r() * 7) - 3;
      if (pick < 0.5) { const jobs = Array.from({ length: n }, (_, k) => ({ key: `${design}/${a + k}`, design }) as SpriteJob); if (a & 1) q.enqueue(jobs, prio); else q.enqueue(jobs); }
      else if (pick < 0.7) q.prioritise(design, prio);
      else if (pick < 0.92) out.push(q.take(n).map((j) => j.key).join(","));
      else if (pick < 0.98) out.push(`c${q.clear((j) => j.key.endsWith(String(a % 10)))}`);
      else if (pick < 0.99) out.push(`C${q.clear()}`);
      out.push(`${q.size()}.${q.size(design)}.${q.has(`${design}/${a}`) ? 1 : 0}`);
    }
    return [s(out.join(";"))];
  },
  "store.budget": ([seed, count, options]) => {
    const r = drawer(uOf(seed!)), b = createFrameBudget(JSON.parse(sOf(options!))), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const pick = r(), ms = (r() - 0.1) * 20;
      if (pick < 0.4) b.work(ms); else if (pick < 0.7) b.spent(ms); else out.push(b.slice({ hidden: pick > 0.95, loading: pick > 0.9 && pick <= 0.95 }));
      out.push(b.cost, b.baking, b.used);
    }
    return [sha(f64(out)), d(b.frame)];
  },
  "store.camera-size": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const w = 2 + Math.floor(r() * 200), h = 2 + Math.floor(r() * 200), m = Math.floor(r() * 6), z = bakeSize({ w, h }, m);
      out.push(z.width, z.height, bakeDistance(0.5 + r() * 200));
    }
    return [sha(f64(out))];
  },
  "bake.host.camera": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const job = { w: 2 + Math.floor(r() * 200), h: 2 + Math.floor(r() * 200), pixelsPerMetre: 1 + r() * 120, angle: r() * 7, pitch: r() * 1.4 } as SpriteJob;
      const margin = Math.floor(r() * 6), far = r() < 0.5, distance = 5 + r() * 200, sun = [r() - 0.5, r(), r() - 0.5] as const;
      const c = bakeCamera(job, { margin, sun, ...(far ? { distance } : {}) });
      out.push(c.width, c.height, ...c.eye, ...c.target, c.fov, ...c.sun, c.ox, c.oy, c.eps, c.yaw);
    }
    return [sha(f64(out))];
  },
  "store.thinned": ([world, eps]) => {
    const w = thinned(JSON.parse(sOf(world!)), dOf(eps!));
    return [s(JSON.stringify([(w.boxes ?? []).map((b) => [...Array.from(b.c), ...Array.from(b.h), b.yaw ?? 0]), (w.wedges ?? []).map((b) => [...Array.from(b.c), ...Array.from(b.h)]), (w.capsules ?? []).map((c) => [...(c.a as number[]), ...(c.b as number[]), c.r])]))];
  },
  "store.key-colour": ([colours]) => [u(keyColourFor(JSON.parse(sOf(colours!))))],
  "store.trim": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const srcW = 16 + Math.floor(r() * 32), srcH = 16 + Math.floor(r() * 32), key = 0x102030, src = new Uint8Array(srcW * srcH * 4), heights = new Uint8Array(srcW * srcH * 4);
      for (let p = 0; p < srcW * srcH; p += 1) { src[p * 4] = 0x10; src[p * 4 + 1] = 0x20; src[p * 4 + 2] = 0x30; }
      const sx = Math.floor(r() * 8), sy = Math.floor(r() * 8), w = 4 + Math.floor(r() * (srcW - 12)), h = 4 + Math.floor(r() * (srcH - 12)), dots = Math.floor(r() * 30), top = r() < 0.5, withH = r() < 0.5, ox = Math.floor(r() * 30), oy = Math.floor(r() * 30);
      for (let k = 0; k < dots; k += 1) {
        const x = sx + Math.floor(r() * w), y = sy + Math.floor(r() * h), o = (y * srcW + x) * 4;
        src[o] = Math.floor(r() * 256); src[o + 1] = Math.floor(r() * 256); src[o + 2] = Math.floor(r() * 256); src[o + 3] = Math.floor(r() * 256);
        heights[o] = Math.floor(r() * 256); heights[o + 1] = Math.floor(r() * 256);
      }
      const t = trimSprite("t", src, srcW, sx, sy, w, h, key, ox, oy, top, withH ? heights : null);
      out.push(u(t.w), u(t.h), d(t.ax), d(t.ay), sha(t.rgba), t.heights ? sha(t.heights) : s("-"));
    }
    return out;
  },
  "store.cache": ([seed, count, withHeights, size, pad, pow2]) => {
    const r = drawer(uOf(seed!)), cache = createSpriteCache(), pack = { size: uOf(size!), pad: uOf(pad!), pow2: uOf(pow2!) === 1 }, keys: string[] = [], out: string[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const key = `s${Math.floor(r() * uOf(count!))}`;
      cache.add([sprite(r, key, uOf(withHeights!) === 1)]);
      if (i % 3 === 0) keys.push(key);
    }
    out.push(u(cache.size), d(cache.bytes));
    const jobs = ["s0", "s1", "s1", "s2", "zz"].map((key) => ({ key }) as SpriteJob);
    out.push(s(cache.missing(jobs).map((j) => j.key).join(",")));
    out.push(u(cache.drop((k) => k.endsWith("7"))), u(cache.size), d(cache.bytes));
    const kept = keys.filter((k) => cache.has(k)), saved = cache.save(kept, pack), all = cache.save(undefined, pack);
    out.push(...pageBytes(saved), ...pageBytes(all), s(JSON.stringify(saved.table)), d(cache.atlas(kept, pack).fill));
    const encoded = encodeBake(all), back = decodeBake(encoded);
    const again = createSpriteCache(), n = again.load(back);
    out.push(sha(encoded), u(n), u(again.size), d(again.bytes), sha(encodeBake(again.save(undefined, pack))));
    out.push(s(JSON.stringify([...rectsOf(saved)].map(([k, v]) => [k, v.page, v.x, v.y, v.w, v.h, v.ax, v.ay]))));
    out.push(...spritesOf(saved).flatMap((t) => [sha(t.rgba), t.heights ? sha(t.heights) : s("-")]));
    out.push(sha(new Uint8Array(atlasOf([...spritesOf(all)].reverse(), pack).pages[0]?.rgba ?? [])));
    return out;
  },
  "store.style-key": ([options]) => [s(bakeStyleKey(JSON.parse(sOf(options!))))],
};
