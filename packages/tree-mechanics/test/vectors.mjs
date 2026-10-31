// Test vectors for keel/tree-mechanics, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

// (A trunk of four 1 m internodes, a 2 m limb east from its top, and a twig on the limb.)
const PIECES = [
  { parent: -1, order: 0, to: [0, 1, 0], r: 0.2 },
  { parent: 0, order: 0, to: [0, 2, 0], r: 0.17 },
  { parent: 1, order: 0, to: [0, 3, 0], r: 0.14 },
  { parent: 2, order: 0, to: [0, 4, 0], r: 0.11 },
  { parent: 3, order: 1, to: [1, 4.2, 0], r: 0.05 },
  { parent: 4, order: 1, to: [2, 4.3, 0], r: 0.035 },
  { parent: 5, order: 2, to: [2.4, 4.6, 0.3], r: 0.015 },
];
const floats = (of) => Float32Array.from(PIECES, of);
const end = (i, axis) => (i < 0 ? 0 : PIECES[i].to[axis]);
const shape = { count: PIECES.length, parent: Int32Array.from(PIECES, (p) => p.parent), order: Uint8Array.from(PIECES, (p) => p.order) };
const pose = {
  grow: new Float32Array(PIECES.length).fill(1), radius: floats((p) => p.r), dead: new Float32Array(PIECES.length), fall: new Float32Array(PIECES.length), rot: new Float32Array(PIECES.length),
  x: floats((p) => p.to[0]), y: floats((p) => p.to[1]), z: floats((p) => p.to[2]),
  baseX: floats((p) => end(p.parent, 0)), baseY: floats((p) => end(p.parent, 1)), baseZ: floats((p) => end(p.parent, 2)),
};

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":2,"digest":"be6980929db946fa5d0b76b3cccd371dac2ebcc062ed3132586e020271c826ea"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a",
  },
  {
    name: "gusts are the same at the same moment",
    run: ({ gustAt }) => [gustAt(0, 0), gustAt(1.25, 2), gustAt(7.5, -3)].map((v) => Math.round(v * 1e3) / 1e3),
    expect: {"count":2,"digest":"be6980929db946fa5d0b76b3cccd371dac2ebcc062ed3132586e020271c826ea"},
  },
  {
    name: "the wood carries less the further out it goes, and each limb keeps its own frequency",
    run: ({ createTreeMechanics }) => {
      const m = createTreeMechanics(shape, { breaks: false });
      m.update(pose, { elapsed: 0, dt: 1 / 60, wind: 0 });
      return Array.from({ length: shape.count }, (_, i) => [m.limbOf(i), Math.round(m.carry(i) * 100) / 100, Math.round(m.frequency(i) * 1000) / 1000]);
    },
    expect: [[0,10000,1.733],[0,10000,1.733],[0,10000,1.733],[0,10000,1.733],[4,13.85,1.812],[4,4.87,1.812],[6,1.02,2.801]],
  },
  {
    name: "ten seconds of wind and snow move the crown the same way",
    run: async ({ createTreeMechanics }) => {
      const m = createTreeMechanics(shape, { breaks: false });
      const tops = [];
      for (let i = 0; i < 600; i += 1) tops.push(m.update(pose, { elapsed: i / 60, dt: 1 / 60, wind: 0.6, dir: 1.5, snow: 0.5, loads: [{ node: 5, mass: 8 }] }).x[6]);
      return digest(tops.map((v) => Math.round(v * 1e3)));
    },
    expect: "f1e055dc56468a3e42e84bd9e0c07e6c097c0cde36e8e561a75b011514a2d8e2",
  },
]);
