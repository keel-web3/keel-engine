// Voxelising a mesh, through the module's own export. soupOf is on both sides. stats.ms is a clock reading, so it is dropped before comparing.
import { createHash } from "node:crypto";
const lcg = (s) => () => { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return s / 4294967296; };
const plain = (g) => {
  const o = {};
  for (const [k, v] of Object.entries(g)) o[k] = k === "stats" ? { ...v, ms: 0 } : k === "emissive" ? [...v] : ArrayBuffer.isView(v) ? { [v.constructor.name]: createHash("sha256").update(Buffer.from(v.buffer, v.byteOffset, v.byteLength)).digest("hex") } : v;
  return o;
};
const same = (a, b, what) => { const x = JSON.stringify(plain(a)), y = JSON.stringify(plain(b)); if (x !== y) throw new Error(`voxelize differs: ${what}\n${x}\n${y}`); };
function stl(tris) {
  const b = new DataView(new ArrayBuffer(84 + tris.length * 50));
  b.setUint32(80, tris.length, true);
  tris.forEach((t, i) => { t.forEach((v, k) => b.setFloat32(84 + i * 50 + 12 + k * 4, v, true)); });
  return new Uint8Array(b.buffer);
}
const blob = (r, n, span) => { const out = []; for (let i = 0; i < n; i += 1) { const c = [r() * span, r() * span, r() * span], t = []; for (let v = 0; v < 3; v += 1) for (let k = 0; k < 3; k += 1) t.push(c[k] + (r() - 0.5) * span * 0.4); out.push(t); } return out; };
const cube = (x, y, z, s) => { const p = (a, b, c) => [x + a * s, y + b * s, z + c * s], f = (a, b, c, d) => [[...a, ...b, ...c], [...a, ...c, ...d]], q = [0, 1].flatMap((a) => [0, 1].flatMap((b) => [0, 1].map((c) => p(a, b, c)))); return [...f(q[0], q[1], q[3], q[2]), ...f(q[4], q[6], q[7], q[5]), ...f(q[0], q[4], q[5], q[1]), ...f(q[2], q[3], q[7], q[6]), ...f(q[0], q[2], q[6], q[4]), ...f(q[1], q[5], q[7], q[3])]; };
export default {
  id: "keel/import",
  suites: [],
  port: true,
  kernels: [{
    name: "voxelize",
    workload: "the module's statue STL, 56 voxels tall sizing to 1.4 m, flood fill",
    make(js, glue, kp) {
      const scene = js.parseModel ? js.parseStl(js.statueSample().bytes) : null, o = js.statueSample().options;
      kp.x.kp_voxelize_hold();
      glue.voxelize(scene, o);
      return {
        runJs: () => js.voxelize(scene, o).occ,
        runWasm: () => glue.voxelize(scene, o).occ,
        inner: (m) => kp.x.kp_voxelize_repeat(m),
        check() {
          const r = lcg(13);
          let count = 0;
          const cases = [[[[0, 0, 0, 1, 0, 0, 0, 1, 0]], {}], [[[1, 1, 1, 1, 1, 1, 1, 1, 1]], {}], [[[0, 0, 0, 1, 1, 1, 2, 2, 2]], { voxels: 8 }], [cube(-4, -3, 2, 3), { voxels: 12 }], [cube(1e4, -1e4, 0, 1), { voxels: 6 }], [cube(0, 0, 0, 1), { unit: 0.25, surface: "conservative" }], [cube(0, 0, 0, 1), { tall: 9, fill: "none" }], [cube(0, 0, 0, 1), { voxels: 8, fill: "parity" }], [cube(0, 0, 0, 1), { voxels: 8, retainSurfaceBindings: true }], [cube(0, 0, 0, 1), { voxels: 8, maxWorkingBytes: 1e9 }]];
          for (let i = 0; i < 230; i += 1) {
            const span = i % 4 === 0 ? 1 + r() * 100 : 1;
            const tris = i % 3 === 0 ? blob(r, 1 + ((r() * 40) | 0), span) : [...cube(r() * 2 - 4, r(), r(), 0.5 + r()), ...cube(r(), -r() * 3, r() * 3, 0.5 + r()), ...blob(r, (r() * 6) | 0, 2)];
            cases.push([tris, { voxels: 4 + ((r() * 20) | 0), ...(i % 5 === 0 ? { fill: "none" } : {}), ...(i % 7 === 0 ? { surface: "conservative" } : {}), ...(i % 6 === 0 ? { height: 0.5 + r() * 2 } : {}), ...(i % 11 === 0 ? { scale: 0.1 + r() } : {}) }]);
          }
          for (const [tris, o] of cases) {
            const scene = js.parseStl(stl(tris), { metres: count % 2 ? 1 : 0.01 });
            same(js.voxelize(scene, o), glue.voxelize(scene, o), `${count} ${JSON.stringify(o)}`);
            count += 1;
          }
          // Two nodes, two materials, one glowing, one out of range; each cell's colour and source come through.
          for (let i = 0; i < 12; i += 1) {
            const a = js.parseStl(stl([...cube(0, 0, 0, 2), ...cube(1, 1, 1, 2)])), b = js.parseStl(stl(cube(1.5, 0.5, 0.5, 1.5)));
            const p = (s, material) => ({ ...s.meshes[0].primitives[0], material, colours: new Float32Array(s.meshes[0].primitives[0].positions.length / 3 * 4).map((_, j) => ((j * 7) % 11) / 10) });
            const scene = { ...a, meshes: [{ name: "a", primitives: [p(a, 0)] }, { name: "b", primitives: [p(b, i % 3)] }], nodes: [a.nodes[0], { ...a.nodes[0], name: "two", mesh: 1 }], materials: [{ name: "red", colour: [0.9, 0.1, 0.2, 1] }, { name: "lamp", colour: [1, 1, 0.5, 1], emissive: [1, 1, 0] }] };
            same(js.voxelize(scene, { voxels: 10 + i }), glue.voxelize(scene, { voxels: 10 + i }), `materials ${i}`);
            count += 1;
          }
          for (const c of js.SAMPLES()) {
            const g = c.format === "stl" ? js.parseStl(c.bytes) : c.format === "glb" ? js.parseGltf(c.bytes) : null;
            if (!g) continue;
            same(js.voxelize(g, c.options), glue.voxelize(g, c.options), c.name);
            count += 1;
          }
          for (const f of [(a) => a.voxelize(js.parseStl(stl(cube(0, 0, 0, 1))), { unit: 1e-4 }), (a) => a.voxelize(js.parseStl(stl(cube(0, 0, 0, 1))), { unit: -1 })]) { let x = "", y = ""; try { f(js); } catch (e) { x = e.message; } try { f(glue); } catch (e) { y = e.message; } if (!x || x !== y) throw new Error(`voxelize refusal differs: ${x} / ${y}`); count += 1; }
          return count;
        },
      };
    },
  }],
};
