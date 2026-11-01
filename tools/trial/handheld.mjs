// A domed key, the one geometry kernel handheld owns outright (its shells are studio's loft, and its prints are canvas).
const bits = (a, b) => a.length === b.length && Buffer.compare(Buffer.from(a.buffer, a.byteOffset, a.byteLength), Buffer.from(b.buffer, b.byteOffset, b.byteLength)) === 0;
const lcg = (s) => () => { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return s / 4294967296; };
const same = (a, b, what) => { for (const k of ["positions", "normals", "uvs", "ao", "indices"]) if (!bits(a[k], b[k])) throw new Error(`domeKey ${k} differs: ${what}`); };
// The profile and table the glue would send, for the inner loop only.
function inputs(r, top, segments, bevel) {
  const shoulder = 0.85, dome = 0.55, steps = bevel + 4, p = [r, -1.4, r, top - dome - shoulder];
  for (let i = 1; i <= bevel + 2; i += 1) { const a = (i / (bevel + 2)) * (Math.PI / 2); p.push(r - shoulder + Math.cos(a) * shoulder, top - dome - shoulder + Math.sin(a) * shoulder); }
  const rr = r - shoulder, R = (rr * rr + dome * dome) / (2 * dome);
  for (let i = 1; i <= steps; i += 1) { const x = rr * (1 - i / steps); p.push(Math.max(0, x), top - dome + (Math.sqrt(Math.max(0, R * R - x * x)) - (R - dome))); }
  const t = [];
  for (let s = 0; s <= segments; s += 1) { const a = (s / segments) * Math.PI * 2; t.push(Math.cos(a), Math.sin(a)); }
  return [Float64Array.from(p), Float64Array.from(t)];
}
export default {
  id: "keel/handheld",
  suites: [],
  port: true,
  kernels: [{
    name: "domeKey",
    workload: "one A button at the solo level of detail: radius 4.75, 56 segments, bevel 7",
    make(js, glue, kp) {
      const a = [4.75, 2.4, 56, 7], [p, t] = inputs(...a), at = kp.put(p), to = kp.put(t);
      kp.x.kp_dome_prepare(at, p.length / 2, 56, to);
      kp.x.kp_free(at); kp.x.kp_free(to);
      return {
        runJs: () => js.domeKey(...a).normals,
        runWasm: () => glue.domeKey(...a).normals,
        inner: (m) => kp.x.kp_dome_repeat(m),
        check() {
          const r = lcg(41), cases = [[0, 0, 1, 0], [1, 0, 3, 0], [0.85, 2, 8, 1], [-4, -3, 8, 2], [1e6, 1e6, 12, 3], [1e-9, 1e-9, 6, 0], [NaN, 2, 6, 1], [4, Infinity, 6, 1], [4, 2, 0, 1], [4, 2, 2.5, 1], [4, 2, 6, 1.5]];
          for (let i = 0; i < 240; i += 1) cases.push([r() * 12 - 2, r() * 6 - 2, 3 + ((r() * 60) | 0), (r() * 9) | 0]);
          for (const c of cases) same(js.domeKey(...c), glue.domeKey(...c), JSON.stringify(c));
          return cases.length;
        },
      };
    },
  }],
};
