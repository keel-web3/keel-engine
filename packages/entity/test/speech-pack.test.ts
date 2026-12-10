import { test } from "node:test";
import assert from "node:assert/strict";
import { decodeLexPack, encodeLexPack, type LexEntry } from "../src/speech/lexpack.ts";
import { CODE_ESCAPE, codePhone, phoneCodes } from "../src/speech/arpabet.ts";

const FIXTURE: LexEntry[] = [
  { word: "toy", phones: ["T", "OY1"] },
  { word: "boyhood", phones: ["B", "OY1", "HH", "UH2", "D"] }, // UH2: escaped stress-2 vowel
  { word: "boycott", phones: ["B", "OY1", "K", "AA2", "T"] }, // AA2: direct stress-2 code
  { word: "boy", phones: ["B", "OY1"] },
  { word: "a", phones: ["AH0"] },
  { word: "o'clock", phones: ["AH0", "K", "L", "AA1", "K"] },
  { word: "twenty-one", phones: ["T", "W", "EH1", "N", "T", "IY0", "W", "AH1", "N"] },
  { word: "employ", phones: ["EH0", "M", "P", "L", "OY2"] }, // OY2 at the end of an entry
  { word: "nation", stress: [1, 0] }, // stress-only entry
  { word: "x", stress: [] },
];

const sortByWord = (es: readonly LexEntry[]) => [...es].sort((a, b) => (a.word < b.word ? -1 : 1));

test("6-bit pack round trip on a small fixture (front coding, stress 0/1/2, escapes, stress-only entries)", () => {
  const pack = encodeLexPack(FIXTURE);
  assert.deepEqual(decodeLexPack(pack), sortByWord(FIXTURE));
  const pack8 = encodeLexPack(FIXTURE, { width: 8 });
  assert.deepEqual(decodeLexPack(pack8), sortByWord(FIXTURE));
  assert.ok(pack.length < pack8.length, "6-bit codes are smaller than byte codes before compression");
});

test("front coding shares prefixes and the pack is deterministic", () => {
  const a = encodeLexPack(FIXTURE), b = encodeLexPack([...FIXTURE].reverse());
  assert.deepEqual(a, b);
  // boy, boycott, boyhood: the second and third share "boy"
  const decoded = decodeLexPack(a).map((e) => e.word);
  assert.deepEqual(decoded.slice(1, 4), ["boy", "boycott", "boyhood"]);
  assert.equal(a[24 + 2], 3, "boycott stores only its suffix after the shared 'boy'");
  assert.equal(a[24 + 3], 3, "boyhood shares 'boy' with boycott");
});

test("every stressed phone has a code that decodes back to itself", () => {
  for (const v of ["AA", "AE", "AH", "AO", "AW", "AY", "EH", "ER", "EY", "IH", "IY", "OW", "OY", "UH", "UW"]) {
    for (const s of [0, 1, 2]) {
      const codes = phoneCodes(`${v}${s}`);
      if (codes[0] === CODE_ESCAPE) assert.equal(s, 2);
      else assert.equal(codePhone(codes[0]!), `${v}${s}`);
    }
  }
  assert.throws(() => phoneCodes("AH"), /stressed/);
});

test("a damaged pack is rejected, not half-read", () => {
  const pack = encodeLexPack(FIXTURE);
  assert.throws(() => decodeLexPack(pack.subarray(0, pack.length - 3)));
  const bad = pack.slice(); bad[0] = 0;
  assert.throws(() => decodeLexPack(bad), /lexpack/);
});
