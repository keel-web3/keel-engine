// The TypeScript side of bake's instances, unit streams and art: what native/keel/test/vectors/bake_art_ops.cpp is held to.

import { IDLE_PERIOD, IDLE_STYLES, LayerInstances, SpriteInstances, groundArtPixels, layerStream, unitFrame } from "../../packages/bake/src/index.ts";
import { wallArtPixels } from "../../packages/bake/src/wall-art.ts";
import { drawer, sha } from "./maths-ops.ts";
import { s, sOf, u, uOf, type Op } from "./tokens.ts";

const f64 = (a: ArrayLike<number>): Float64Array => Float64Array.from(a as number[]);
const int = (r: () => number, n: number): number => Math.floor(r() * n);

export const BAKE_ART_OPS: Record<string, Op> = {
  "art.wall": () => [sha(wallArtPixels())],
  "art.ground": () => [sha(groundArtPixels())],
  "art.instances": ([seed, count]) => {
    const r = drawer(uOf(seed!)), a = new SpriteInstances(16), b = new LayerInstances(16), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const v = Array.from({ length: 13 }, () => r() * 500 - 100);
      const x = a.push(v[0]!, v[1]!, v[2]!, v[3]!, v[4]!, v[5]!, v[6]!, v[7]!, v[8]!, v[9]!, v[10]!, v[11]!), y = b.push(v[0]!, v[1]!, v[2]!, v[3]!, v[4]!, v[5]!, v[6]!, v[7]!, v[8]!, v[9]!, v[10]!, v[11]!, v[12]!);
      out.push(x ? 1 : 0, y ? 1 : 0, a.count, b.count);
      if (i % 20 === 19) { out.push(...a.data, ...b.data); a.clear(); b.clear(); }
    }
    return [sha(f64(out))];
  },
  "art.stream": ([seed, layer]) => {
    const out: number[] = [];
    for (const unit of [0, 1, 7, 65535, 65536, 65537, 131073, 1000000]) { const st = layerStream(sOf(seed!), unit, sOf(layer!)); for (let i = 0; i < 16; i += 1) out.push(st.f()); }
    return [sha(f64(out))];
  },
  "art.unit-frame": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const frames = 1 + int(r, 12), cycle = r() < 0.5 ? 0 : r() * 4, period = 0.2 + r() * 5, speed = 0.88 + r() * 0.24, stride = 0.9 + r() * 0.2, idle = int(r, 5), phase = int(r, 64) / 64, dist = r() * 100, time = r() * 100;
      out.push(unitFrame({ name: "c", frames, loop: true, cycle, speed: 0, period }, { speed, stride, idle, phase }, dist, time));
    }
    return [sha(f64(out)), s(IDLE_STYLES.join(",")), sha(f64(IDLE_PERIOD)), u(1)];
  },
};
