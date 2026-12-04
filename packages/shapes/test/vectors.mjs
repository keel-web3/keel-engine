import { engineVectors } from "../../keel/src/vectors.ts";

const plate = { op: "cut", parts: [{ shape: "box" }, { shape: "cylinder", params: { radius: 0.2, height: 2 } }] };

export default await engineVectors(import.meta.url, [{
  name: "a cut plate keeps its surface, bounds and open bore",
  run(api) {
    const mesh = api.meshOf(plate, { detail: 1 });
    const field = api.sdfOf(plate);
    return { vertices: mesh.positions.length / 3, triangles: mesh.indices.length / 3, bounds: api.boundsOf(plate),
      signs: [0, 0.4, 1].map((x) => Math.sign(field(x, 0, 0))) };
  },
  expect: { vertices: 3574, triangles: 7148, bounds: { min: [-0.5, -0.5, -0.5], max: [0.5, 0.5, 0.5] }, signs: [1, -1, 1] },
}]);
