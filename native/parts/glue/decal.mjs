// keel/decal: rasterize's text path and imageTexels over the part. An image doc, a bad glyph or font, a plain array of pixels and odd sizes stay in JavaScript.
export const overrides = (kp, js) => {
  const x = kp.x;
  const glyphsFit = (g) => { for (let i = 0; i < g.length; i += 1) { const v = g[i]; if (!Number.isInteger(v) || v < 0 || v > 63) return false; } return true; };
  const inksFit = (inks) => inks.every((k) => Number.isFinite(k.light) && Number.isFinite(k.chroma) && Number.isFinite(k.hue));
  const size = (v) => Number.isSafeInteger(v) && v >= 1 && v <= 16384;
  return {
    rasterize(d, options) {
      if (d.kind !== "text" || options === null) return js.rasterize(d, options);
      const scale = options === undefined || options.scale === undefined ? 1 : options.scale;
      if (typeof scale !== "number" || !(scale < 65) || !(scale > -1e9) || (d.font !== 0 && d.font !== 1) || !Array.isArray(d.glyphs) || !glyphsFit(d.glyphs)) return js.rasterize(d, options);
      const s = Math.max(1, Math.floor(scale));
      const g = Uint8Array.from(d.glyphs), at = kp.put(g);
      x.kp_rasterize(at, g.length, d.font, d.style | 0, s, d.inks.length);
      x.kp_free(at);
      return { width: x.kp_raster_width(), height: x.kp_raster_height(), texels: kp.out() };
    },
    imageTexels(rgba, w, h, inks, maxW = 96, maxH = 64) {
      const bytes = rgba instanceof Uint8Array || rgba instanceof Uint8ClampedArray;
      if (!bytes || !size(w) || !size(h) || rgba.length < w * h * 4 || !(maxW > 0) || !(maxH > 0) || !Number.isFinite(maxW) || !Number.isFinite(maxH) || !inksFit(inks)) return js.imageTexels(rgba, w, h, inks, maxW, maxH);
      const s = Math.min(1, maxW / w, maxH / h);
      const tw = Math.max(1, Math.round(w * s)), th = Math.max(1, Math.round(h * s));
      const p = kp.put(new Uint8Array(rgba.buffer, rgba.byteOffset, w * h * 4));
      const k = x.kp_alloc(inks.length * 24 + 8), list = new Float64Array(x.memory.buffer, k, inks.length * 3);
      inks.forEach((ink, i) => { list[i * 3] = ink.light; list[i * 3 + 1] = ink.chroma; list[i * 3 + 2] = ink.hue; });
      x.kp_image_texels(p, w, h, k, inks.length, tw, th);
      x.kp_free(k); x.kp_free(p);
      return { width: tw, height: th, texels: kp.out() };
    },
  };
};
