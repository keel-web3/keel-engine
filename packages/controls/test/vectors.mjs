// Test vectors for keel/controls, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":31,"digest":"c96ceae1ca4be94d7c2e23a449189dadf389bf03c927e4a1ce828587d708b173"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "2e91ac250301b95de80ced72ed4e5f1f1a7509cd8a75bdd18cba707841d48edb",
  },
  {
    name: "an iPad asking for the desktop site is still a tablet, and a DualSense shows Cross",
    run: ({ classifyDevice, padFamily, PAD_GLYPHS }) => {
      const ipad = classifyDevice({ touchPoints: 5, coarse: true, anyFine: false, hover: false, userAgent: "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7)", standalone: false, orientation: true });
      return [ipad.kind, ipad.os, PAD_GLYPHS[padFamily("DualSense Wireless Controller (Vendor: 054c)")].a.label];
    },
    expect: ["tablet", "ios", "✕"],
  },
]);
