// keel/handheld: domeKey over the part. The profile and the cos and sin table are worked out here with Math, since the part links no math.
// Segments or bevels that aren't plain whole numbers stay in JavaScript.
export const overrides = (kp, js) => ({
  domeKey(r, top, segments, bevel) {
    if (!Number.isInteger(segments) || segments < 1 || !Number.isInteger(bevel) || bevel < 0) return js.domeKey(r, top, segments, bevel);
    const shoulder = 0.85, dome = 0.55, steps = bevel + 4, n = 2 + (bevel + 2) + steps;
    const prof = new Float64Array(n * 2);
    prof[0] = r; prof[1] = -1.4; prof[2] = r; prof[3] = top - dome - shoulder;
    let at = 4;
    for (let i = 1; i <= bevel + 2; i += 1) {
      const a = (i / (bevel + 2)) * (Math.PI / 2);
      prof[at++] = r - shoulder + Math.cos(a) * shoulder;
      prof[at++] = top - dome - shoulder + Math.sin(a) * shoulder;
    }
    const rr = r - shoulder, R = (rr * rr + dome * dome) / (2 * dome);
    for (let i = 1; i <= steps; i += 1) {
      const x = rr * (1 - i / steps);
      prof[at++] = Math.max(0, x);
      prof[at++] = top - dome + (Math.sqrt(Math.max(0, R * R - x * x)) - (R - dome));
    }
    const table = new Float64Array((segments + 1) * 2);
    for (let s = 0; s <= segments; s += 1) { const a = (s / segments) * Math.PI * 2; table[s * 2] = Math.cos(a); table[s * 2 + 1] = Math.sin(a); }
    const x = kp.x, a = kp.put(prof), b = kp.put(table);
    const ok = x.kp_dome(a, n, segments, b);
    x.kp_free(a); x.kp_free(b);
    kp.check(ok);
    const buf = kp.out(Uint8Array).buffer, [p, i] = new Uint32Array(buf, 0, 2);
    const positions = new Float32Array(buf.slice(8, 8 + p * 4)), normals = new Float32Array(buf.slice(8 + p * 4, 8 + p * 8));
    const t = (p / 3) * 2, uvs = new Float32Array(buf.slice(8 + p * 8, 8 + p * 8 + t * 4));
    return { positions, normals, uvs, ao: new Float32Array(p / 3).fill(1), indices: new Uint32Array(buf.slice(8 + p * 8 + t * 4, 8 + p * 8 + t * 4 + i * 4)) };
  },
});
