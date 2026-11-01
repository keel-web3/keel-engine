// exportGameBoyBackground is the module's compiler. flipRows and gifIndexer are smaller, and the rest is recorders and canvases.
const rng = (seed) => () => { seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const outcome = (f, ...a) => { try { return { v: f(...a) }; } catch (e) { return { e: `${e.name}: ${e.message}` }; } };
const same = (a, b) => {
  if (a.e !== b.e) return false;
  if (a.e !== undefined) return true;
  const ka = Object.keys(a.v), kb = Object.keys(b.v);
  if (ka.join() !== kb.join()) return false;
  for (const k of ka) {
    const p = a.v[k], q = b.v[k];
    if (k === "tiles") { if (p.length !== 2 || q.length !== 2 || Buffer.compare(p[0], q[0]) || Buffer.compare(p[1], q[1]) || p[0].constructor !== q[0].constructor) return false; }
    else if (ArrayBuffer.isView(p)) { if (p.constructor !== q.constructor || Buffer.compare(p, q)) return false; }
    else if (!Object.is(p, q)) return false;
  }
  return true;
};

// A title card's shape: sky gradient, hills, a blocky building, a hard edge of text-like bars, a little noise.
function scene(w, h, seed, mode) {
  const r = rng(seed), rgba = new Uint8Array(w * h * 4);
  const colour = [[Math.floor(r() * 256), Math.floor(r() * 256), Math.floor(r() * 256)], [Math.floor(r() * 256), Math.floor(r() * 256), Math.floor(r() * 256)], [Math.floor(r() * 256), Math.floor(r() * 256), Math.floor(r() * 256)]];
  for (let y = 0; y < h; y += 1) for (let x = 0; x < w; x += 1) {
    const at = (y * w + x) * 4, hill = h * (0.6 + 0.12 * Math.sin(x * 0.11 + seed)), inBlock = x > w * 0.3 && x < w * 0.55 && y > h * 0.35;
    let c = [Math.floor(90 + 120 * y / h), Math.floor(140 + 80 * y / h), 235], a = 255;
    if (y > hill) c = [40 + (x * 7 & 31), 120 + (y * 5 & 31), 60];
    if (inBlock) c = ((x >> 2) + (y >> 2)) & 1 ? [180, 170, 150] : [120, 80, 70];
    if (y < h * 0.14 && (x >> 1) % 5 < 3) c = [250, 240, 90];
    if (mode === 1 && r() < 0.25) c = [Math.floor(r() * 256), Math.floor(r() * 256), Math.floor(r() * 256)];
    if (mode === 2) { c = colour[Math.floor(r() * 3)]; a = r() < 0.2 ? Math.floor(r() * 256) : 255; }
    if (mode === 3) a = (x * 3 + y) & 255;
    if (mode === 4) c = [Math.floor(r() * 256), Math.floor(r() * 256), Math.floor(r() * 256)];
    rgba[at] = c[0]; rgba[at + 1] = c[1]; rgba[at + 2] = c[2]; rgba[at + 3] = a;
  }
  return { width: w, height: h, rgba };
}

export default {
  id: "keel/capture",
  suites: [],
  port: true,
  kernels: [{
    name: "exportGameBoyBackground",
    workload: "a 320 by 288 scene to the 160 by 144 CGB background",
    make(js, glue, kp) {
      const image = scene(320, 288, 3, 0), x = kp.x, at = kp.put?.(image.rgba) ?? 0;
      x.kp_gb_prepare(at, 320, 288, 160, 144, 0, 0, 255, 255, 255);
      if (at) x.kp_free(at);
      return {
        runJs: () => js.exportGameBoyBackground(image, { target: "chromatic" }),
        runWasm: () => glue.exportGameBoyBackground(image, { target: "chromatic" }),
        inner: (m) => x.kp_gb_repeat(m),
        check() {
          const g = rng(1234), any = (l) => l[Math.floor(g() * l.length)];
          let count = 0;
          const one = (image, options) => {
            const a = outcome(js.exportGameBoyBackground, image, options), b = outcome(glue.exportGameBoyBackground, image, options);
            if (!same(a, b)) throw new Error(`exportGameBoyBackground differs on ${image.width}x${image.height} ${JSON.stringify(options)}: ${a.e} / ${b.e}`);
            count += 1;
          };
          for (let i = 0; i < 240; i += 1) {
            const w = 1 + Math.floor(g() * 200), h = 1 + Math.floor(g() * 200), image = scene(w, h, i, i % 5);
            const small = i % 12 !== 11;
            const options = { target: any(["game-boy", "game-boy-color", "chromatic", undefined]), width: small ? any([8, 16, 32, 48, 64, undefined]) : any([160, 256]), height: small ? any([8, 16, 24, 40, 64, undefined]) : any([144, 256]), fit: any(["contain", "stretch", undefined]), background: any([undefined, [0, 0, 0], [12, 200, 77], [255, 255, 255]]) };
            one(g() < 0.1 ? { ...image, rgba: new Uint8ClampedArray(image.rgba) } : image, options);
          }
          // Past the limits of unique tiles and of eight palettes.
          one(scene(256, 256, 7, 4), { width: 256, height: 256, target: "game-boy" });
          one(scene(256, 256, 8, 4), { width: 256, height: 256 });
          one(scene(160, 144, 9, 4), {});
          one(scene(64, 64, 10, 2), { width: 64, height: 64 });
          one(scene(4, 300, 11, 0), { width: 256, height: 8 });
          one(scene(300, 3, 12, 0), { width: 8, height: 256 });
          // Refusals, which JavaScript words.
          const base = scene(16, 16, 1, 0);
          for (const o of [{ width: 7 }, { width: 264 }, { height: 0 }, { width: 8.5 }, { target: "native" }, { target: 16 }, { target: "nope" }, { fit: "cover" }, { background: [1, 2] }, { background: [1, 2, 256] }, { background: [1, 2, 0.5] }, { background: new Uint8Array(3) }]) one(base, o);
          for (const m of [{ width: 0, height: 4, rgba: new Uint8Array(0) }, { width: 2, height: 2, rgba: new Uint8Array(4) }, { width: 2, height: 2, rgba: new Array(16).fill(9) }, { width: 2, height: 2, rgba: new Float32Array(16).fill(9) }]) one(m, {});
          return count;
        },
      };
    },
  }],
};
