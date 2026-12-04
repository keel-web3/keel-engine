// Test vectors for keel/object, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":93,"digest":"561df5723b427712d0206e19ea429179fe972a640ee2bc7c84172f49dc7dc568"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "e8111038362628fc37db38516b95eaf2ddf6acc74ef4d8ac4bc6109d2d4e48a5",
  },
  {
    name: "text hashes and choice grids",
    run: ({ hashText, gridOf }) => [hashText("keel"), gridOf([0, 1]), gridOf(["a", "b", "c"])],
    expect: ["11ufognflif",[0,1],["a","b","c"]],
  },
  {
    name: "piece streams replay",
    run: ({ pieceStream }) => { const s = pieceStream("0x07", 2); return [s.f(), s.int(0, 9), s.pick(["x", "y"])]; },
    expect: [0.2865142822265625,2,"y"],
  },
]);
