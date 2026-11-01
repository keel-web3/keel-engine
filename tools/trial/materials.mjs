const OPTIONS = { size: 512, pixels: 16, seed: 7 };
const FAMILIES = "bark,foliage,autumn,snow";
const flat = (a) => [a.width, a.height, a.rgba, a.families, a.columns, a.blocks, a.pixels, a.art.width, a.art.height, a.art.rgba];

export default {
  id: "keel/materials",
  suites: ["materials"],
  kernels: [{
    name: "paintProceduralAtlas",
    workload: "512 wide, four families, 6 by 6 cells of 16 pixels",
    make(js, glue, kp) {
      const [at, n] = kp.text(FAMILIES);
      kp.x.kp_paint_prepare(at, n, 6, 16, 512, 7, 0.5);
      kp.x.kp_free(at);
      return { runJs: () => flat(js.paintProceduralAtlas(OPTIONS)), runWasm: () => flat(glue.paintProceduralAtlas(OPTIONS)), inner: (m) => kp.x.kp_paint_repeat(m) };
    },
  }, {
    name: "quantize",
    workload: "a 192 by 192 atlas to 16 colours",
    make(js, glue, kp) {
      const rgba = js.paintProceduralAtlas(OPTIONS).art.rgba, at = kp.put(rgba);
      kp.x.kp_quantize_prepare(at, rgba.length, 16);
      kp.x.kp_free(at);
      const pair = (q) => [q.palette, q.indices];
      return { runJs: () => pair(js.quantize(rgba, 16)), runWasm: () => pair(glue.quantize(rgba, 16)), inner: (m) => kp.x.kp_quantize_repeat(m) };
    },
  }, {
    name: "resampleArea",
    workload: "512 by 512 to 128 by 128",
    make(js, glue, kp) {
      const a = js.paintProceduralAtlas(OPTIONS), image = { width: a.width, height: a.height, rgba: a.rgba }, at = kp.put(a.rgba);
      kp.x.kp_resample_prepare(at, a.width, a.height, 128, 128);
      kp.x.kp_free(at);
      const flatImage = (r) => [r.width, r.height, r.rgba];
      return { runJs: () => flatImage(js.resampleArea(image, 128, 128)), runWasm: () => flatImage(glue.resampleArea(image, 128, 128)), inner: (m) => kp.x.kp_resample_repeat(m) };
    },
  }],
};
