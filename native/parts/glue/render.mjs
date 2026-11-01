// keel/render: screenTile over the part. A size or a name it can't take goes to JavaScript.
export const overrides = (kp, js) => ({
  screenTile(id, tile = 192) {
    if (typeof id !== "string" || !Number.isSafeInteger(tile) || tile < 0 || tile > 4096) return js.screenTile(id, tile);
    const x = kp.x, [at, n] = kp.text(id), ok = x.kp_screen_tile(at, n, tile);
    x.kp_free(at);
    return ok ? kp.out() : js.screenTile(id, tile);
  },
});
