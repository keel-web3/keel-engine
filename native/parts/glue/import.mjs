// keel/import: voxelize over the part. The scene's own flattening (soupOf) stays in JavaScript. A .vox, textures, skins, parity fill, retained bindings and
// anything voxelize refuses go to JavaScript, which also throws the refusals.
export const overrides = (kp, js) => ({
  voxelize(scene, opts = {}) {
    const whole = () => js.voxelize(scene, opts);
    const fill = opts?.fill ?? "flood";
    if (!opts || scene.voxels || opts.retainSkinning || opts.retainSurfaceBindings || opts.maxWorkingBytes !== undefined || (fill !== "flood" && fill !== "none")
      || scene.nodes.some((n) => n.skin !== undefined) || scene.materials.some((m) => m.texture)) return whole();
    const t0 = typeof performance !== "undefined" ? performance.now() : 0;
    const soup0 = js.soupOf(scene, opts);
    if (!soup0.count) return whole();
    const lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity], P0 = soup0.positions;
    for (let i = 0; i < soup0.count * 3; i += 1) for (let k = 0; k < 3; k += 1) { const v = P0[i * 3 + k]; if (!Number.isFinite(v)) return whole(); if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v; }
    let P = P0, sizing = 1;
    if (opts.height) {
      const k = opts.height / Math.max(1e-9, hi[1] - lo[1]);
      sizing = k;
      P = Float32Array.from(P0, (v) => v * k);
      for (let a = 0; a < 3; a += 1) { lo[a] *= k; hi[a] *= k; }
    }
    const ext = [hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]];
    const longest = Math.max(...ext, 1e-9);
    const unit = opts.unit ?? (opts.tall ? Math.max(ext[1], 1e-9) / opts.tall : longest / (opts.voxels ?? 48));
    if (!(unit > 0)) return whole();
    const size = [Math.max(1, Math.ceil(ext[0] / unit - 1e-6)), Math.max(1, Math.ceil(ext[1] / unit - 1e-6)), Math.max(1, Math.ceil(ext[2] / unit - 1e-6))];
    const cells = size[0] * size[1] * size[2];
    if (!Number.isSafeInteger(cells) || !size.every(Number.isSafeInteger) || cells > (opts.maxCells ?? 4_000_000)) return whole();
    const origin = [lo[0] - (size[0] * unit - ext[0]) / 2, lo[1], lo[2] - (size[2] * unit - ext[2]) / 2];
    for (const v of P) if (!Number.isFinite(v)) return whole();
    const emissive = new Set();
    scene.materials.forEach((m, i) => { if (m.emissive && m.emissive[0] + m.emissive[1] + m.emissive[2] > 0.3) emissive.add(i); });
    const mats = new Float64Array(scene.materials.length * 3);
    scene.materials.forEach((m, i) => { mats[i * 3] = m.colour[0]; mats[i * 3 + 1] = m.colour[1]; mats[i * 3 + 2] = m.colour[2]; });
    const x = kp.x, n = soup0.count;
    const held = [P.subarray(0, n * 9), soup0.node.subarray(0, n), soup0.mesh.subarray(0, n), soup0.material.subarray(0, n), soup0.colours.subarray(0, n * 12), mats].map((a) => kp.put(a));
    const ok = x.kp_voxelize(...held, n, scene.materials.length, size[0], size[1], size[2], unit, origin[0], origin[1], origin[2], fill === "none" ? 1 : 0, (opts.surface ?? "thin") === "thin" ? 1 : 0);
    for (const at of held) x.kp_free(at);
    kp.check(ok);
    const b = kp.out(Uint8Array).buffer;
    let at = 0;
    const take = (Type, len) => { const v = new Type(b.slice(at, at + len * Type.BYTES_PER_ELEMENT)); at += len * Type.BYTES_PER_ELEMENT; return v; };
    const colour = take(Float32Array, cells * 3), node = take(Int32Array, cells), mesh = take(Int32Array, cells), material = take(Int32Array, cells), depth = take(Uint16Array, cells), occ = take(Uint8Array, cells);
    const ms = typeof performance !== "undefined" ? performance.now() - t0 : 0;
    return {
      size, unit, origin, occ, node, mesh, material, colour, joint: new Int32Array(cells).fill(-1), weight: new Float32Array(cells), depth,
      nodeNames: scene.nodes.map((m) => m.name), materialNames: scene.materials.map((m) => m.name), emissive, skinned: soup0.skinned,
      scale: scene.metres * (opts.scale ?? 1) * sizing, stats: { triangles: soup0.count, surface: x.kp_voxelize_count(0), interior: x.kp_voxelize_count(1), ms: Math.round(ms) },
    };
  },
});
