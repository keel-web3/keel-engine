import { test, beforeEach } from "node:test";
import assert from "node:assert/strict";
import { gzipSync } from "node:zlib";
import { clearPackCache, createPronouncer } from "../src/speech/pronounce.ts";
import { encodeLexPack, type LexEntry } from "../src/speech/lexpack.ts";
import { CARRIER_BYTES, memoryPackSource, sha256Hex, type PackChunkSource, type PackPin } from "../src/speech/loader.ts";
import { normalizeText, normalizeWords, numberWords } from "../src/speech/normalize.ts";
import { rulesPronounce, rulesPronounceStressed } from "../src/speech/rules.ts";
import { isPhoneme } from "../src/speech/arpabet.ts";

// A tier-2 pack fixture: an invented word only the pack knows, and an override of a core word so the lookup order shows.
const PACK_ENTRIES: LexEntry[] = [
  { word: "zorblax", phones: ["Z", "AO1", "R", "B", "L", "AE2", "K", "S"] },
  { word: "the", phones: ["DH", "IY1"] },
  { word: "nation", stress: [1, 0] },
];

function fixture(entries: readonly LexEntry[], compression: 0 | 1 = 1, id = "0xpack") {
  const decoded = encodeLexPack(entries);
  const stored = compression === 1 ? new Uint8Array(gzipSync(decoded, { level: 9 })) : decoded;
  const pin: PackPin = { id, sha256: sha256Hex(decoded), byteLength: decoded.length };
  return { source: memoryPackSource({ [id]: { decoded, stored, compression } }), pin, decoded, stored };
}

const SAMPLE = "Mr. Smith said: the 42 nations walked to St. Mary's at 9! Zorblax?";
const tier1Text = () => createPronouncer().pronounceText(SAMPLE);

beforeEach(() => clearPackCache());

test("rules alone give phones for any word, ARPAbet only", () => {
  for (const w of ["cat", "nation", "zorblax", "qwxz", "it's", "a"]) {
    const p = rulesPronounce(w);
    assert.ok(p.length > 0, w);
    assert.ok(p.every(isPhoneme), `${w}: ${p.join(" ")}`);
  }
  assert.deepEqual(rulesPronounceStressed("cat"), ["K", "AE1", "T"]);
});

test("mocked RPC success: the pack is pulled, verified and consulted before the core pack", async () => {
  const { source, pin } = fixture(PACK_ENTRIES);
  const p = createPronouncer();
  assert.equal(p.sourceOf("zorblax"), "rules");
  assert.deepEqual(await p.loadPack(source, { pin }), { tier: 2 });
  assert.equal(p.tier, 2);
  assert.equal(p.sourceOf("zorblax"), "pack");
  assert.deepEqual(p.pronounce("zorblax"), ["Z", "AO", "R", "B", "L", "AE", "K", "S"]);
  assert.deepEqual(p.pronounceStressed("Zorblax"), ["Z", "AO1", "R", "B", "L", "AE2", "K", "S"]);
  assert.deepEqual(p.pronounce("the"), ["DH", "IY"], "pack outranks core");
  assert.equal(p.sourceOf("keel"), "lexicon", "the project lexicon outranks everything");
});

test("mocked RPC success across several 23,000-byte carriers, and the session cache by sha256", async () => {
  const many: LexEntry[] = Array.from({ length: 9000 }, (_, i) => ({ word: `w${i.toString(36)}x`, phones: ["W", "AH1", "N", "S", "T", "IY0"] }));
  const { source, pin, stored } = fixture([...PACK_ENTRIES, ...many], 0);
  assert.ok(stored.length > 2 * CARRIER_BYTES, `fixture spans ${Math.ceil(stored.length / CARRIER_BYTES)} carriers`);
  let slugReads = 0;
  const counting: PackChunkSource = { record: (id) => source.record(id), slug: (id, i) => { slugReads += 1; return source.slug(id, i); } };
  assert.equal((await createPronouncer().loadPack(counting, { pin })).tier, 2);
  assert.equal(slugReads, Math.ceil(stored.length / CARRIER_BYTES));
  // a second pronouncer in the same session gets the cached table without touching the source
  const dead: PackChunkSource = { record: () => Promise.reject(new Error("offline")), slug: () => Promise.reject(new Error("offline")) };
  const p2 = createPronouncer();
  assert.deepEqual(await p2.loadPack(dead, { pin }), { tier: 2 });
  assert.equal(p2.sourceOf("zorblax"), "pack");
});

test("failure: a rejecting source leaves tier 1, which still pronounces, unchanged", async () => {
  const { pin } = fixture(PACK_ENTRIES);
  const failing: PackChunkSource = { record: () => Promise.reject(new Error("rpc down")), slug: () => Promise.reject(new Error("rpc down")) };
  const p = createPronouncer();
  const r = await p.loadPack(failing, { pin });
  assert.equal(r.tier, 1);
  assert.match(r.reason ?? "", /rpc down/);
  assert.equal(p.tier, 1);
  assert.ok(p.pronounce("zorblax").length > 0);
  assert.equal(p.sourceOf("zorblax"), "rules");
  assert.deepEqual(p.pronounceText(SAMPLE), tier1Text());
});

test("timeout: a source that never answers falls back after the configured time", async () => {
  const { pin } = fixture(PACK_ENTRIES);
  const hanging: PackChunkSource = { record: () => new Promise(() => undefined), slug: () => new Promise(() => undefined) };
  const p = createPronouncer();
  const started = performance.now();
  const r = await p.loadPack(hanging, { pin, timeoutMs: 50 });
  assert.equal(r.tier, 1);
  assert.match(r.reason ?? "", /Timed out after 50 ms/);
  assert.ok(performance.now() - started < 2000);
  assert.deepEqual(p.pronounceText(SAMPLE), tier1Text());
});

test("bad hash: tampered carrier bytes or a record that disagrees with the pin both fall back", async () => {
  const { pin, decoded } = fixture(PACK_ENTRIES);
  // (1) the record claims the pinned digest, but the bytes served are different
  const tampered = decoded.slice(); tampered[tampered.length - 1] = tampered[tampered.length - 1]! ^ 0x41;
  const lying: PackChunkSource = {
    record: async () => ({ digest: pin.sha256, byteLength: pin.byteLength, storedByteLength: tampered.length, compression: 0, chunkCount: 1 }),
    slug: async () => [tampered, false] as const,
  };
  const p = createPronouncer();
  const r1 = await p.loadPack(lying, { pin });
  assert.equal(r1.tier, 1);
  assert.match(r1.reason ?? "", /digest mismatch/);
  // (2) a whole other pack, honestly recorded, is not the pinned one
  const other = fixture([{ word: "zorblax", phones: ["B", "AA1"] }]);
  const r2 = await p.loadPack(other.source, { pin: { ...pin, id: "0xpack" } });
  assert.equal(r2.tier, 1);
  assert.match(r2.reason ?? "", /pinned digest/);
  assert.equal(p.sourceOf("zorblax"), "rules");
  assert.deepEqual(p.pronounceText(SAMPLE), tier1Text());
});

test("determinism: same input, same output, across calls and pronouncers", () => {
  const a = createPronouncer(), b = createPronouncer();
  const words = ["the", "nation", "zorblax", "through", "colonel", "1984", "it's"];
  for (const w of words) {
    assert.deepEqual(a.pronounce(w), a.pronounce(w));
    assert.deepEqual(a.pronounce(w), b.pronounce(w));
  }
  assert.deepEqual(a.pronounceText(SAMPLE), b.pronounceText(SAMPLE));
  assert.equal(JSON.stringify(a.pronounceText(SAMPLE)), JSON.stringify(tier1Text()));
});

test("pronounceText: words carry phones, pauses pass through", () => {
  const out = createPronouncer().pronounceText("Hello, world.");
  assert.deepEqual(out.map((t) => (t.kind === "word" ? t.text : t.pause)), ["hello", "short", "world", "long"]);
  for (const t of out) if (t.kind === "word") assert.ok(t.phones.every(isPhoneme));
});

test("normalisation: case, punctuation, apostrophes, abbreviations, numbers, pauses", () => {
  assert.deepEqual(normalizeText("Mr. Smith, Mrs. Jones; Dr. Who: St. Mary's on Elm St. Now!"), [
    { kind: "word", text: "mister" }, { kind: "word", text: "smith" }, { kind: "pause", pause: "short", mark: "," },
    { kind: "word", text: "missus" }, { kind: "word", text: "jones" }, { kind: "pause", pause: "short", mark: ";" },
    { kind: "word", text: "doctor" }, { kind: "word", text: "who" }, { kind: "pause", pause: "short", mark: ":" },
    { kind: "word", text: "saint" }, { kind: "word", text: "mary's" }, { kind: "word", text: "on" }, { kind: "word", text: "elm" },
    { kind: "word", text: "street" }, { kind: "pause", pause: "long", mark: "." }, { kind: "word", text: "now" },
    { kind: "pause", pause: "long", mark: "!" },
  ]);
  assert.deepEqual(normalizeWords("Don’t 'quote' me—ok?"), ["don't", "quote", "me", "ok"]);
  assert.deepEqual(normalizeWords("0 7 13 40 99 100 101 999 1000 2024 9999 1,500 3.14 21st 2nd"), [
    "zero", "seven", "thirteen", "forty", "ninety", "nine", "one", "hundred", "one", "hundred", "one",
    "nine", "hundred", "ninety", "nine", "one", "thousand", "two", "thousand", "twenty", "four",
    "nine", "thousand", "nine", "hundred", "ninety", "nine", "one", "thousand", "five", "hundred",
    "three", "point", "one", "four", "twenty", "first", "second",
  ]);
  for (let n = 0; n <= 9999; n += 1) assert.ok(numberWords(n).length > 0);
  // pauses merge (longest wins) and never lead
  assert.deepEqual(normalizeText("... wait, . go?!"), [
    { kind: "word", text: "wait" }, { kind: "pause", pause: "long", mark: "." }, { kind: "word", text: "go" },
    { kind: "pause", pause: "long", mark: "?" },
  ]);
});
