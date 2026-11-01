// keel/bake: lookMesh, poseMatrices and mulMatrix over the part. A world crosses as doubles. Only float32 matrices cross, because the part reads float32
// where the TypeScript reads whatever numbers it's given.
export const overrides = (kp, js) => {
  const x = kp.x;
  const pa = x.kp_mul_a(), pb = x.kp_mul_b();
  let ma = new Float32Array(x.memory.buffer, pa, 16), mb = new Float32Array(x.memory.buffer, pb, 16);
  const flat = (world) => {
    const boxes = world.boxes ?? [], wedges = world.wedges ?? [], capsules = world.capsules ?? [];
    const o = new Float64Array(3 + (boxes.length + wedges.length) * 19 + capsules.length * 8);
    o[0] = boxes.length; o[1] = wedges.length; o[2] = capsules.length;
    let i = 3;
    const box = (b) => {
      const c = b.c, h = b.h, top = b.top, grid = b.grid;
      o[i] = c[0]; o[i + 1] = c[1]; o[i + 2] = c[2]; o[i + 3] = h[0] ?? 0; o[i + 4] = h[1] ?? 0; o[i + 5] = h[2] ?? 0; o[i + 6] = b.yaw ?? 0; o[i + 7] = b.mat ?? 0;
      o[i + 8] = b.kind === "wedge" ? 1 : 0; o[i + 9] = b.lo ?? 0; o[i + 10] = b.skin ?? 0;
      if (top) { o[i + 11] = 1; o[i + 12] = top[0]; o[i + 13] = top[1]; }
      if (grid) { o[i + 14] = 1; o[i + 15] = grid[0]; o[i + 16] = grid[1]; o[i + 17] = grid[2] ?? 0; o[i + 18] = grid[3] ?? 0; }
      i += 19;
    };
    boxes.forEach(box); wedges.forEach(box);
    for (const c of capsules) { o[i] = c.a[0]; o[i + 1] = c.a[1]; o[i + 2] = c.a[2]; o[i + 3] = c.b[0]; o[i + 4] = c.b[1]; o[i + 5] = c.b[2]; o[i + 6] = c.r; o[i + 7] = c.mat ?? 0; i += 8; }
    return o;
  };
  const read = (m) => {
    const b = x.memory.buffer, t = new Uint32Array(b, x.kp_look_table(m), 20).slice(), f = (i) => new Float32Array(b.slice(t[i], t[i] + t[12 + i] * 4));
    const out = { positions: f(0), normals: f(1), attrs: f(2), bodies: f(3), indices: new Uint32Array(b.slice(t[4], t[4] + t[16] * 4)) };
    if (t[5] !== 0) out.facade = f(5);
    const n = new Float64Array(x.memory.buffer, x.kp_look_numbers(m), 8).slice();
    if (t[18] !== 0) out.capsuleShader = { a: new Float32Array(b.slice(t[6], t[6] + t[8] * 4)), b: new Float32Array(b.slice(t[7], t[7] + t[9] * 4)), bounds: Array.from(n.subarray(0, 6)), capsules: t[10] };
    if (t[19] !== 0) out.shaderDetail = { mesh: read(t[19]), error: n[6], maxPixels: n[7] };
    return out;
  };
  return {
    lookMesh(world, options = {}) {
      const { around = 12, rings = 3, bounds, chordError, shaderLod } = options;
      const w = kp.put(flat(world)), bp = bounds ? kp.put(Float64Array.from(bounds)) : 0;
      kp.check(x.kp_look_mesh(w, around, rings, chordError ?? 0, shaderLod === false ? 0 : 1, bp));
      x.kp_free(w);
      if (bp) x.kp_free(bp);
      return read(x.kp_look_held());
    },
    poseMatrices(rest, posed) {
      const a = kp.put(flat(rest)), b = kp.put(flat(posed));
      kp.check(x.kp_pose(a, b));
      x.kp_free(a); x.kp_free(b);
      return kp.out(Float32Array);
    },
    mulMatrix(a, b) {
      if (!(a instanceof Float32Array) || !(b instanceof Float32Array)) return js.mulMatrix(a, b);
      if (ma.buffer !== x.memory.buffer) { ma = new Float32Array(x.memory.buffer, pa, 16); mb = new Float32Array(x.memory.buffer, pb, 16); }
      ma.set(a); mb.set(b);
      const at = x.kp_mul();
      return new Float32Array(x.memory.buffer.slice(at, at + 64));
    },
  };
};
