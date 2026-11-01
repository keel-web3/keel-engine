// keel/materials: paintProceduralAtlas, quantize and resampleArea over the part. Custom palettes and refusals stay in JavaScript.
const whole = Number.isInteger;

export const overrides = (kp, js) => {
  const x = kp.x;
  const bytes = (ptr, n) => new Uint8Array(x.memory.buffer, ptr, n).slice();
  return {
    paintProceduralAtlas(options = {}) {
      const { families = ["bark", "foliage", "autumn", "snow"], columns = 6, pixels = 16, size = 512, seed = 1, palettes = {}, variance = 0.5 } = options;
      if (Object.keys(palettes).length > 0 || !whole(columns) || !whole(pixels) || !whole(size) || !Number.isFinite(seed) || families.some((f) => f.includes(","))) return js.paintProceduralAtlas(options);
      const [at, n] = kp.text(families.join(","));
      const ok = x.kp_paint(at, n, columns, pixels, size, seed, variance);
      x.kp_free(at);
      if (!ok) return js.paintProceduralAtlas(options);
      const width = x.kp_atlas_width(), height = x.kp_atlas_height(), artW = x.kp_atlas_art_width(), artH = x.kp_atlas_art_height();
      return { width, height, rgba: bytes(x.kp_atlas_rgba(), width * height * 4), families, columns, blocks: x.kp_atlas_blocks(), pixels, art: { width: artW, height: artH, rgba: bytes(x.kp_atlas_art(), artW * artH * 4) } };
    },

    quantize(rgba, colours) {
      if (!whole(colours) || rgba.length % 4 !== 0) return js.quantize(rgba, colours);
      const at = kp.put(rgba);
      const ok = x.kp_quantize(at, rgba.length, colours);
      x.kp_free(at);
      if (!ok) return js.quantize(rgba, colours);
      return { palette: bytes(x.kp_cut_palette(), x.kp_cut_palette_len()), indices: bytes(x.kp_cut_indices(), x.kp_cut_indices_len()) };
    },

    resampleArea(image, width, height) {
      if (!whole(width) || !whole(height) || !whole(image.width) || !whole(image.height) || image.rgba.length !== image.width * image.height * 4) return js.resampleArea(image, width, height);
      const at = kp.put(image.rgba);
      const ok = x.kp_resample(at, image.width, image.height, width, height);
      x.kp_free(at);
      return ok ? { width, height, rgba: bytes(x.kp_resized(), width * height * 4) } : js.resampleArea(image, width, height);
    },
  };
};
