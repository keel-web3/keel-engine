// Test vectors for keel/lit, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":113,"digest":"38d783ff2788407771ab5bc4df0dc168d466e81f0e3b0d9c23388ec228f76c09"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "41aad2331cae7a85506ce68de0f24b28d94e9083bb69305684164b71cd0150f7",
  },
  {
    name: "a matrix composes and inverts to the same numbers",
    run: ({ Matrix4, Quaternion, Vector3 }) => {
      const m = new Matrix4().compose(new Vector3(1, 2, 3), new Quaternion(0, 0.6, 0, 0.8), new Vector3(2, 2, 2));
      const p = new Vector3(0.5, -1, 4).applyMatrix4(m);
      const back = p.clone().applyMatrix4(m.clone().invert());
      return [Array.from(m.elements), p.toArray(), back.toArray().map((v) => Math.round(v * 1e9) / 1e9)];
    },
    expect: [[0.56,0,-1.92,0,0,2,0,0,1.92,0,0.56,0,1,2,3,1],[8.96,0,4.28],[0.5,-1,4]],
  },
  {
    name: "a colour reads from hex the same way",
    run: ({ Color }) => { const c = new Color(); c.setRGB(0.25, 0.5, 0.75); return [c.getHex(), c.r, c.g, c.b]; },
    expect: [9026785,0.25,0.5,0.75],
  },
  {
    name: "a box's geometry has the same shape",
    run: async ({ box }) => {
      const g = box(2, 4, 6, 2, 3, 4);
      g.computeBoundingBox();
      return { vertices: g.getAttribute("position").count, triangles: g.getIndex().count / 3, min: g.boundingBox.min.toArray(), max: g.boundingBox.max.toArray(), digest: await digest(Array.from(g.getAttribute("position").array)) };
    },
    expect: {"vertices":94,"triangles":104,"min":[-1,-2,-3],"max":[1,2,3],"digest":"09fcfd8adb6effc20d2a5dc8d195c6e3a0b556704e517bd31509181fd858c62d"},
  },
]);
