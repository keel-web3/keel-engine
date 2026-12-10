// Test vectors for keel/builder, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":120,"digest":"26108ee0f8bf1d01ef5f8ff2367763d56ebe30cd09b60a99ce6ea74ae3534fab"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "e114cd2972e935fbc67b175c0fcc8707c10961ac86b798af71f064a5f1625ed4",
  },
  {
    name: "base64 round-trips",
    run: ({ toBase64, fromBase64 }) => { const b = toBase64(new Uint8Array([0, 1, 2, 250, 255])); return [b, Array.from(fromBase64(b))]; },
    expect: ["AAEC-v8",[0,1,2,250,255]],
  },
  {
    name: "an empty voxel model",
    run: ({ createVoxels, voxelStats }) => { const v = createVoxels({ unit: 0.1, name: "v" }); return [v.name, v.unit, voxelStats(v)]; },
    expect: ["v",0.1,{"box":0,"bytes":15,"cells":0,"text":24}],
  },
]);
