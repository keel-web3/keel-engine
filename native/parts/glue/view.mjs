// keel/view: terrain meshes over the part. A custom `shade` callback stays in JavaScript. `material` stays here too: asked once per type and part
// the rectangle uses, then written over the codes the part leaves, so it must answer the same for the same type and part.
export const overrides = (kp, js) => {
  const x = kp.x;
  const terrainRectMesh = (t, rect, o) => {
    const [i0, j0, i1, j1] = rect;
    if (o.shade || ![i0, j0, i1, j1].every(Number.isInteger) || i0 < 0 || j0 < 0 || i1 > t.width || j1 > t.depth) return js.terrainRectMesh(t, rect, o);
    const water = o.water ?? 4, drop = o.waterDrop ?? 0.08;
    const floor = o.floor === null ? null : o.floor ?? js.lowestLevel(t) - 2;
    const held = [t.height, t.type, t.flags, t.dir, t.water].map((a) => kp.put(a));
    const ok = x.kp_terrain_rect(...held, t.width, t.depth, t.tileSize, t.stepHeight, drop, floor === null ? 0 : 1, floor ?? 0, i0, j0, i1, j1);
    for (const at of held) x.kp_free(at);
    kp.check(ok);
    const all = kp.out(Float32Array), v = x.kp_terrain_meta(6);
    const positions = all.slice(0, v * 3), normals = all.slice(v * 3, v * 6), looks = all.slice(v * 6, v * 10);
    const materials = new Map();
    for (let i = 0; i < looks.length; i += 4) {
      const code = looks[i];
      if (code < 0) { looks[i] = water; continue; }
      let m = materials.get(code);
      if (m === undefined) { m = o.material(code >> 1, code & 1 ? "face" : "top"); materials.set(code, m); }
      looks[i] = m;
    }
    const y0 = x.kp_terrain_meta(0), y1 = x.kp_terrain_meta(1), ts = t.tileSize;
    return {
      positions, normals, looks, triangles: positions.length / 9,
      bounds: [i0 * ts, Number.isFinite(y0) ? y0 : 0, j0 * ts, i1 * ts, Number.isFinite(y1) ? y1 : 0, j1 * ts],
      counts: { tops: x.kp_terrain_meta(2), faces: x.kp_terrain_meta(3), water: x.kp_terrain_meta(4), skirts: x.kp_terrain_meta(5) },
    };
  };
  return { terrainRectMesh, terrainChunkMesh: (t, chunk, o) => terrainRectMesh(t, t.chunkRect(chunk), o) };
};
