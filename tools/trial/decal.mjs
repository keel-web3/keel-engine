// A sponsor's text decal, fully styled at scale 4, and a picture brought down to the 96 x 64 image limit in four inks.
const rng = (seed) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
const hex = (v) => JSON.stringify(v, (_, x) => (ArrayBuffer.isView(x) ? Buffer.from(x.buffer, x.byteOffset, x.byteLength).toString("hex") : x));
const outcome = (f) => { try { return f(); } catch (e) { return `threw ${e.constructor.name}: ${e.message}`; } };
const INKS = [{ light: 0.95, chroma: 0.02, hue: 90 }, { light: 0.6, chroma: 0.2, hue: 25 }, { light: 0.35, chroma: 0.12, hue: 260 }, { light: 0.15, chroma: 0.02, hue: 300 }];
const picture = (w, h, seed = 3) => { const r = rng(seed), b = new Uint8Array(w * h * 4); for (let y = 0; y < h; y += 1) for (let x = 0; x < w; x += 1) { const i = (y * w + x) * 4; b[i] = (x * 255 / w) | 0; b[i + 1] = (y * 255 / h) | 0; b[i + 2] = (r() * 255) | 0; b[i + 3] = (r() * 300) | 0; } return b; };
const inkList = (r) => Array.from({ length: Math.floor(r() * 5) }, () => { const u = r(); return u < 0.2 ? { light: 0, chroma: 0, hue: 0 } : u < 0.3 ? { light: 1, chroma: 0.4, hue: -30 } : u < 0.4 ? { light: 1.2, chroma: 0.5, hue: 720 } : { light: r(), chroma: r() * 0.4, hue: r() * 360 }; });

export default {
  id: "keel/decal",
  suites: [],
  port: true,
  kernels: [{
    name: "rasterize",
    workload: "two lines, 28 glyphs, every style, scale 4",
    make(js, glue, kp) {
      const doc = { kind: "text", inks: INKS, font: 0, style: 15, glyphs: js.toGlyphs("KEEL RACING TEAM\nSPONSOR 2026").glyphs };
      let ready = false;
      return {
        runJs: () => js.rasterize(doc, { scale: 4 }),
        runWasm: () => glue.rasterize(doc, { scale: 4 }),
        inner(m) {
          if (!ready) { const g = Uint8Array.from(doc.glyphs), at = kp.put(g); kp.x.kp_rasterize_prepare(at, g.length, 0, 15, 4, 4); kp.x.kp_free(at); ready = true; }
          return kp.x.kp_rasterize_repeat(m);
        },
        check() {
          const r = rng(41);
          let n = 0;
          const one = (d, o) => {
            const a = outcome(() => hex(js.rasterize(d, o))), b = outcome(() => hex(glue.rasterize(d, o)));
            if (a !== b) throw new Error(`rasterize differs: ${JSON.stringify(d).slice(0, 200)} ${JSON.stringify(o)}\n${a.slice(0, 200)}\n${b.slice(0, 200)}`);
            n += 1;
          };
          for (let i = 0; i < 300; i += 1) {
            const glyphs = Array.from({ length: Math.floor(r() * 40) }, () => (r() < 0.1 ? 63 : Math.floor(r() * 64)));
            const d = { kind: "text", inks: INKS.slice(0, Math.floor(r() * 5)), font: i % 2, style: Math.floor(r() * 16), glyphs };
            one(d, i % 3 === 0 ? undefined : { scale: [1, 2, 3, 1.5, 0, -2, 0.2][i % 7] });
          }
          const d = { kind: "text", inks: INKS, font: 0, style: 3, glyphs: [1, 2] };
          for (const o of [null, {}, { scale: NaN }, { scale: "2" }, { scale: 100 }, { scale: undefined }]) one(d, o);
          for (const bad of [{ ...d, glyphs: [64] }, { ...d, glyphs: [-1] }, { ...d, glyphs: [1.5] }, { ...d, font: 2 }, { ...d, font: "0" }, { ...d, glyphs: new Uint8Array([1, 2, 63, 3]) }, { ...d, style: 16 + 7 }, { ...d, style: -1 }, { ...d, style: undefined }, { ...d, inks: Array(9).fill(INKS[0]), style: 7 }, { ...d, kind: "other" }, { kind: "image", inks: INKS, width: 2, height: 2, texels: new Uint8Array([0, 1, 2, 3]) }]) one(bad);
          return n;
        },
      };
    },
  }, {
    name: "imageTexels",
    workload: "256 by 256 RGBA down to 64 by 64, four inks",
    make(js, glue, kp) {
      const rgba = picture(256, 256);
      let ready = false;
      return {
        runJs: () => js.imageTexels(rgba, 256, 256, INKS),
        runWasm: () => glue.imageTexels(rgba, 256, 256, INKS),
        inner(m) {
          if (!ready) {
            const p = kp.put(rgba), k = kp.x.kp_alloc(96);
            new Float64Array(kp.x.memory.buffer, k, 12).set(INKS.flatMap((i) => [i.light, i.chroma, i.hue]));
            kp.x.kp_image_prepare(p, 256, 256, k, 4, 64, 64);
            kp.x.kp_free(k); kp.x.kp_free(p);
            ready = true;
          }
          return kp.x.kp_image_repeat(m);
        },
        check() {
          const r = rng(43);
          let n = 0;
          const one = (...args) => {
            const a = outcome(() => hex(js.imageTexels(...args))), b = outcome(() => hex(glue.imageTexels(...args)));
            if (a !== b) throw new Error(`imageTexels differs on ${JSON.stringify(args.slice(1))}\n${a.slice(0, 200)}\n${b.slice(0, 200)}`);
            n += 1;
          };
          for (let i = 0; i < 260; i += 1) {
            const w = 1 + Math.floor(r() * 150), h = 1 + Math.floor(r() * 120), pic = picture(w, h, i + 5), inks = inkList(r);
            if (i % 4 === 0) one(new Uint8ClampedArray(pic.buffer), w, h, inks);
            else if (i % 4 === 1) one(pic, w, h, inks, 1 + Math.floor(r() * 96), 1 + Math.floor(r() * 64));
            else if (i % 4 === 2) one(pic, w, h, inks, 200, 200);
            else one(pic, w, h, inks, 0.5 + r() * 20, 0.5 + r() * 20);
          }
          const pic = picture(8, 8);
          for (const args of [[pic.subarray(4), 7, 7, INKS], [pic, 0, 8, INKS], [pic, 8, 0, INKS], [pic, 9, 9, INKS], [pic, 8, 8, INKS, 0, 8], [pic, 8, 8, INKS, -4, 8], [pic, 8, 8, INKS, NaN, 8], [pic, 8, 8, INKS, Infinity, Infinity], [pic, 1.5, 8, INKS], [Array.from(pic), 8, 8, INKS], [new Uint8Array(0), 2, 2, INKS], [pic, 8, 8, [{ light: NaN, chroma: 0, hue: 0 }]]]) one(...args);
          return n;
        },
      };
    },
  }],
};
