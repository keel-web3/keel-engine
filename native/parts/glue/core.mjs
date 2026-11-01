// keel/core: the quantizer, encodeGif and fbm2 over the part. A frame's buffers are copied in and its indices copied out on every call.
const whole = Number.isInteger;

export const overrides = (kp, js) => {
  const x = kp.x;
  const gone = new FinalizationRegistry(({ id, arena }) => { x.kp_quantizer_free(id); x.kp_free(arena); });
  const screenCode = (name) => { const [at, n] = kp.text(String(name)); const c = x.kp_screen_code(at, n); x.kp_free(at); return c; };
  return {
    fbm2(px, py, s = 0, octaves = 3) {
      if ((s | 0) !== s || (octaves | 0) !== octaves) return js.fbm2(px, py, s, octaves);
      return x.kp_fbm2(px, py, s, octaves);
    },

    createQuantizer(spec) {
      const fallback = js.createQuantizer(spec);
      const { width, height, screens, ramps, lums, halo = js.HALO_SCREEN } = spec;
      if (!(lums instanceof Float32Array)) return fallback;
      const list = [...screens, halo], flat = new Int32Array(list.length * 3);
      for (let i = 0; i < list.length; i += 1) {
        const s = list[i], c = s ? screenCode(s.id) : -1;
        if (c < 0 || !whole(s.steps) || !whole(s.bias)) return fallback;
        flat.set([c, s.steps, s.bias], i * 3);
      }
      const slots = [ramps.key, ramps.accent, ramps.outside, ramps.accent2].flatMap((r) => [r.base, r.len]);
      if (!slots.every(whole)) return fallback;
      const sAt = kp.put(flat), rAt = kp.put(new Int32Array(slots)), lAt = kp.put(lums);
      const id = x.kp_quantizer_new(width, height, sAt, screens.length, rAt, lAt, lums.length, sAt + screens.length * 12);
      x.kp_free(sAt); x.kp_free(rAt); x.kp_free(lAt);
      const n = width * height, arena = x.kp_alloc(n * 9);
      const accent = arena + n * 4, layer = accent + n, halos = layer + n, cyc = halos + n, into = cyc + n;
      const bytes = [["accent", accent], ["layer", layer], ["halo", halos], ["cyc", cyc]];
      function quantize(buf, region = null, out = new Uint8Array(n), t = 0) {
        if (!(buf.L instanceof Float32Array) || buf.L.length !== n || out.length !== n || !bytes.every(([k]) => buf[k] instanceof Uint8Array && buf[k].length === n)) return fallback(buf, region, out, t);
        new Float32Array(x.memory.buffer, arena, n).set(buf.L);
        const heap = kp.heap();
        for (const [k, at] of bytes) heap.set(buf[k], at);
        // (Pixels outside the region keep what `out` held.)
        if (region) heap.set(out, into);
        const r = region ?? [0, 0, 0, 0];
        if (!x.kp_quantize(id, arena, accent, layer, halos, cyc, into, region ? 1 : 0, r[0], r[1], r[2], r[3], t)) return fallback(buf, region, out, t);
        out.set(kp.heap().subarray(into, into + n));
        return out;
      }
      gone.register(quantize, { id, arena });
      return quantize;
    },

    encodeGif(spec) {
      const { width, height, palette, frames, loop = 0, once = false } = spec;
      const list = [...frames], n = width * height;
      const again = () => js.encodeGif({ ...spec, frames: list });
      if (list.length === 0 || !whole(n) || !whole(loop) || !list.every((f) => f.pixels instanceof Uint8Array && f.pixels.length === n && whole(f.delay))) return again();
      const colours = new Uint8Array(palette.length * 3);
      for (let i = 0; i < palette.length; i += 1) {
        const c = palette[i] ?? [0, 0, 0];
        for (let k = 0; k < 3; k += 1) { if (!whole(c[k]) || c[k] < 0 || c[k] > 255) return again(); colours[i * 3 + k] = c[k]; }
      }
      const pAt = kp.put(colours);
      const began = x.kp_gif_begin(width, height, pAt, palette.length, loop, once ? 1 : 0);
      x.kp_free(pAt);
      if (!began) return again();
      const at = x.kp_alloc(n);
      for (const f of list) { kp.heap().set(f.pixels, at); x.kp_gif_add(at, n, f.delay); }
      x.kp_free(at);
      if (!x.kp_gif_end()) return again();
      return kp.out();
    },
  };
};
