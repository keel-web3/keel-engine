// keel/tiles: paintTileAtlas, importTileAtlas and blobIndex over the part. Refusals stay in JavaScript.
const whole = Number.isInteger;

export const overrides = (kp, js) => {
  const x = kp.x;
  const atlasOut = (system, mode) => {
    const width = x.kp_atlas_width(), height = x.kp_atlas_height();
    return { system, tile: x.kp_atlas_tile(), cols: x.kp_atlas_cols(), rows: x.kp_atlas_rows(), variants: x.kp_atlas_variants(), width, height, rgba: new Uint8Array(x.memory.buffer, x.kp_atlas_rgba(), width * height * 4).slice(), mode };
  };
  return {
    blobIndex: (mask) => x.kp_blob_index(mask),

    paintTileAtlas(system, options = {}) {
      const { tile = 16, seed = 1, rough = 0.12, grow = 0, round = 0.7, rim = true, shadow = 1 } = options;
      if (!whole(tile)) return js.paintTileAtlas(system, options);
      const [at, n] = kp.text(String(system));
      const ok = x.kp_paint_tiles(at, n, tile, seed, rough, grow, round, rim ? 1 : 0, shadow);
      x.kp_free(at);
      return ok ? atlasOut(system, "shade") : js.paintTileAtlas(system, options);
    },

    importTileAtlas(image, spec) {
      const { layout, tile, at: origin = [0, 0], variants = 1, order } = spec, system = layout === "rpgmaker-a2" ? "blob47" : layout;
      const fitted = order === undefined || (order.length === js.SYSTEM_TILES[system]?.count && order.every(whole));
      if (!(image.rgba instanceof Uint8Array) || !whole(tile) || image.rgba.length !== image.width * image.height * 4 || !fitted) return js.importTileAtlas(image, spec);
      const rAt = kp.put(image.rgba), oAt = kp.put(new Int32Array(order ?? [])), [lAt, n] = kp.text(String(layout));
      const ok = x.kp_import(rAt, image.width, image.height, lAt, n, tile, origin[0], origin[1], variants, oAt, order?.length ?? 0);
      for (const a of [rAt, oAt, lAt]) x.kp_free(a);
      return ok ? atlasOut(system, "color") : js.importTileAtlas(image, spec);
    },
  };
};
