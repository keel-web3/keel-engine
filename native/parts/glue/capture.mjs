// keel/capture: exportGameBoyBackground over the part. Every check stays JavaScript's: what isn't a plain valid export runs there, refusals included.
const TARGETS = ["game-boy", "game-boy-color", "chromatic"];
const dimension = (n) => Number.isSafeInteger(n) && n > 0;

export const overrides = (kp, js) => ({
  exportGameBoyBackground(image, options = {}) {
    const target = options.target ?? "chromatic", width = options.width ?? 160, height = options.height ?? 144, fit = options.fit ?? "contain";
    const bg = options.background ?? [255, 255, 255], rgba = image.rgba;
    const fine = TARGETS.includes(target) && dimension(width) && dimension(height) && width % 8 === 0 && height % 8 === 0 && width <= 256 && height <= 256
      && dimension(image.width) && dimension(image.height) && image.width * image.height <= 16777216
      && (rgba instanceof Uint8Array || rgba instanceof Uint8ClampedArray) && rgba.length === image.width * image.height * 4
      && (fit === "contain" || fit === "stretch")
      && Array.isArray(bg) && bg.length === 3 && bg.every((v) => Number.isInteger(v) && v >= 0 && v <= 255);
    if (!fine) return js.exportGameBoyBackground(image, options);
    const x = kp.x, mono = target === "game-boy", at = kp.put(rgba);
    const ok = x.kp_gb_export(at, image.width, image.height, width, height, mono ? 1 : 0, fit === "stretch" ? 1 : 0, bg[0], bg[1], bg[2]);
    x.kp_free(at);
    if (!ok) return js.exportGameBoyBackground(image, options);
    const b = kp.out(), [tileCount, paletteCount, changedPixels] = new Uint32Array(b.buffer, 0, 3);
    const mapWidth = width / 8, mapHeight = height / 8, cells = mapWidth * mapHeight;
    let o = 12;
    const take = (n) => { const part = b.slice(o, o + n); o += n; return part; };
    const low = Math.min(256, tileCount) * 16, tiles = [take(low), take(tileCount * 16 - low)];
    const tilemap = take(cells), attributes = take(cells), palettes = take(mono ? 0 : paletteCount * 8), preview = take(width * height * 4);
    return { target, width, height, mapWidth, mapHeight, tiles, tileCount, tilemap, attributes, palettes, paletteCount, dmgPalette: 0xe4, preview, changedPixels };
  },
});
