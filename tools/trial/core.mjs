const W = 320, H = 180;
const QUANT = { width: W, height: H, screens: [{ id: "bayer4", steps: 3, bias: 0 }, { id: "halftone", steps: 2, bias: 0 }, { id: "stipple", steps: 4, bias: 1 }, { id: "hatch", steps: 2, bias: 0 }, { id: "ign", steps: 3, bias: 0 }], ramps: { key: { base: 0, len: 8 }, accent: { base: 8, len: 6 }, outside: { base: 14, len: 6 }, accent2: { base: 20, len: 6 } } };

function shadeBuf(js) {
  const b = js.makeBuf(W, H);
  for (let y = 0; y < H; y += 1) for (let x = 0; x < W; x += 1) {
    const k = y * W + x, v = js.fbm2(x * 0.02, y * 0.03, 5);
    b.L[k] = v;
    b.layer[k] = Math.floor(js.vnoise2(x * 0.04, y * 0.04, 2) * 5);
    b.accent[k] = v > 0.62 ? 1 : v > 0.56 ? 2 : v > 0.5 ? 25 : 0;
    b.halo[k] = (x + y) % 37 === 0 ? 1 : 0;
    b.cyc[k] = (x * 3 + y) % 11 === 0 ? 1 : 0;
  }
  return b;
}
function gifFrames(js, width, height, count) {
  const frames = [];
  for (let f = 0; f < count; f += 1) {
    const pixels = new Uint8Array(width * height);
    for (let y = 0; y < height; y += 1) for (let x = 0; x < width; x += 1) pixels[y * width + x] = Math.floor(js.vnoise2((x + f) * 0.05, y * 0.05, 3) * 30);
    frames.push({ pixels, delay: 4 });
  }
  return frames;
}

export default {
  id: "keel/core",
  suites: ["maths", "screens", "dmath-built"],
  kernels: [{
    name: "createQuantizer quantize",
    workload: "one 320 by 180 frame, five layers",
    make(js, glue, kp) {
      const lums = new Float32Array(32).map((_, i) => i / 32), spec = { ...QUANT, lums }, buf = shadeBuf(js);
      const qJs = js.createQuantizer(spec), qWasm = glue.createQuantizer(spec), runWasm = () => qWasm(buf, null, undefined, 0.25);
      runWasm();
      return { runJs: () => qJs(buf, null, undefined, 0.25), runWasm, inner: (m) => kp.x.kp_quantize_repeat(m) };
    },
  }, {
    name: "encodeGif",
    workload: "24 frames of 160 by 120, 32 colours",
    make(js, glue, kp) {
      const x = kp.x, palette = Array.from({ length: 32 }, (_, i) => [i * 8, 255 - i * 8, i * 3]), frames = gifFrames(js, 160, 120, 24), spec = { width: 160, height: 120, palette, frames };
      const pAt = kp.put(new Uint8Array(palette.flat()));
      x.kp_gif_prepare(160, 120, pAt, 32, 0, 0);
      x.kp_free(pAt);
      for (const f of frames) { const at = kp.put(f.pixels); x.kp_gif_prepare_frame(at, f.pixels.length, f.delay); x.kp_free(at); }
      return { runJs: () => js.encodeGif(spec), runWasm: () => glue.encodeGif(spec), inner: (m) => x.kp_gif_repeat(m) };
    },
  }, {
    name: "fbm2",
    workload: "one point, 3 octaves",
    make(js, glue, kp) {
      kp.x.kp_fbm2_prepare(12.25, -3.5, 7, 3);
      return { runJs: () => js.fbm2(12.25, -3.5, 7), runWasm: () => glue.fbm2(12.25, -3.5, 7), inner: (m) => kp.x.kp_fbm2_repeat(m) };
    },
  }],
};
