const flat = (a) => [a.system, a.tile, a.cols, a.rows, a.variants, a.width, a.height, a.rgba, a.mode];
function sheet(width, height) {
  const rgba = new Uint8Array(width * height * 4);
  let st = 11;
  for (let i = 0; i < rgba.length; i += 1) { st = (Math.imul(st, 1664525) + 1013904223) >>> 0; rgba[i] = st >>> 24; }
  return { width, height, rgba };
}

export default {
  id: "keel/tiles",
  suites: ["tiles"],
  kernels: [{
    name: "paintTileAtlas",
    workload: "blob47 at 32 texels a tile",
    make(js, glue, kp) {
      const o = { tile: 32, seed: 3 }, [at, n] = kp.text("blob47");
      kp.x.kp_paint_prepare(at, n, 32, 3, 0.12, 0, 0.7, 1, 1);
      kp.x.kp_free(at);
      return { runJs: () => flat(js.paintTileAtlas("blob47", o)), runWasm: () => flat(glue.paintTileAtlas("blob47", o)), inner: (m) => kp.x.kp_paint_repeat(m) };
    },
  }, {
    name: "importTileAtlas",
    workload: "a 768 by 576 RPG Maker A2 sheet, 48 texels a tile, 4 variants",
    make(js, glue, kp) {
      const image = sheet(768, 576), spec = { layout: "rpgmaker-a2", tile: 48, variants: 4 }, x = kp.x;
      const rAt = kp.put(image.rgba), oAt = x.kp_alloc(4), [lAt, n] = kp.text(spec.layout);
      x.kp_import_prepare(rAt, 768, 576, lAt, n, 48, 0, 0, 4, oAt, 0);
      for (const a of [rAt, oAt, lAt]) x.kp_free(a);
      return { runJs: () => flat(js.importTileAtlas(image, spec)), runWasm: () => flat(glue.importTileAtlas(image, spec)), inner: (m) => x.kp_import_repeat(m) };
    },
  }, {
    name: "blobIndex",
    workload: "one neighbour mask",
    make(js, glue, kp) {
      return { runJs: () => js.blobIndex(173), runWasm: () => glue.blobIndex(173), inner: (m) => kp.x.kp_blob_repeat(m) };
    },
  }],
};
