// keel/camera: dirOf, armPath and bonnetCrest over the part. A world with a distance function of its own, or a mesh not in float32, stays in JavaScript.
// A camera and its rigs stay JavaScript too: their state is live objects a game reads and writes between steps.
const solids = (list) => list ?? [];
function worldBytes(world) {
  const b = solids(world?.boxes), w = solids(world?.wedges), f = new Float64Array((b.length + w.length) * 9);
  let k = 0;
  for (const s of b) k = solid(f, k, s);
  for (const s of w) k = solid(f, k, s);
  return { f, boxes: b.length, wedges: w.length };
}
function solid(f, k, s) {
  f[k] = s.c[0]; f[k + 1] = s.c[1]; f[k + 2] = s.c[2]; f[k + 3] = s.h[0]; f[k + 4] = s.h[1]; f[k + 5] = s.h[2];
  f[k + 6] = s.yaw ?? 0; f[k + 7] = s.kind === "wedge" ? 1 : 0; f[k + 8] = s.lo ?? 0;
  return k + 9;
}
export const overrides = (kp, js) => {
  const x = kp.x;
  return {
    dirOf(yaw, pitch) {
      const at = x.kp_alloc(24);
      x.kp_dir_of(yaw, pitch, at);
      const d = new Float64Array(x.memory.buffer, at, 3), out = [d[0], d[1], d[2]];
      x.kp_free(at);
      return out;
    },
    armPath(world, from, to, radius = 0.2) {
      if (world?.distance) return js.armPath(world, from, to, radius);
      const { f, boxes, wedges } = worldBytes(world), at = kp.put(f), floor = world?.floorY !== undefined;
      const ok = x.kp_arm_path(at, boxes, wedges, floor ? 1 : 0, floor ? world.floorY : 0, from[0], from[1], from[2], to[0], to[1], to[2], radius);
      x.kp_free(at);
      kp.check(ok);
      const q = kp.out(Float64Array), points = [];
      for (let i = 1; i + 2 < q.length; i += 3) points.push([q[i], q[i + 1], q[i + 2]]);
      return { points, reach: q[0] };
    },
    bonnetCrest(meshes, from, cell = 0.025, across = 0.02) {
      for (const m of meshes) if (!(m.positions instanceof Float32Array)) return js.bonnetCrest(meshes, from, cell, across);
      x.kp_crest_begin(from, cell, across);
      for (const m of meshes) {
        const ix = m.indices instanceof Uint32Array ? m.indices : Uint32Array.from(m.indices);
        const p = kp.put(m.positions), i = kp.put(ix);
        x.kp_crest_add(p, m.positions.length, i, ix.length);
        x.kp_free(p); x.kp_free(i);
      }
      x.kp_crest_end();
      return Array.from(kp.out(Float64Array));
    },
  };
};
