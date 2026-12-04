// Test vectors for keel/bake, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    // (Re-pinned for live meshes and volumes: 13 exports added -- mesh.ts (lookMesh, mergeMeshes, meshMatrix,
    // mulMatrix, poseMatrices, MESH_LIGHTS) and volumes.ts (VolumeInstances, VOLUME_KIND, VOLUME_FLOATS). Nothing that
    // was there changed.)
    // (Re-pinned for the depth sprites (7a5fb59): 27 exports added -- depth.ts (HEIGHT_STEPS, OCCLUSION_LAYERS, SPRITE_DEPTH_GLSL and its functions) and raycast.ts (rayBox/Wedge/Capsule, raycastWorld, placeWorld). Nothing that was there changed.)
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":237,"digest":"b6dd2515cf9d34942ffeddfef7c76d88bf3076e3d587834a19fb57d1ba9d0cc5"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "9ee9b6ef633dd13ae2023612791eef8b7b21bccab90035b03d6e2cc565ba2345",
  },
  {
    name: "texels encode and decode",
    run: ({ encodeTexel, decodeTexel }) => { const t = encodeTexel({ slot: 3, edge: true, behind: false, shade: 2, u: 5, v: 9 }); return [t, decodeTexel(t)]; },
    expect: [[132,2,5,9],null],
  },
  {
    name: "directions and content hashes",
    run: ({ directionFor, contentHash }) => [directionFor(0.3, 0, 8), directionFor(2.9, 1.1, 16), contentHash("keel")],
    expect: [4,13,"da7b74cc6680ae91"],
  },
]);
