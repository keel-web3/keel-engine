// Dev tool (not shipped): measure the encodings, the core-pack size curve and accuracy, and regenerate
// src/speech/core-pack.ts.
//   node build-packs.ts [--corpus corpus.json] [--freq list.tsv --freq-total T] [--core N] [--write-core] [--quick]
//                       [--json out.json]
// --freq ranks words by an external frequency list (word<TAB>count, sorted; T = all tokens it was counted from)
// instead of the corpus's training split; the corpus's held-out split still measures running-text coverage/accuracy.
// --quick skips the timed encodings (a)-(c).
// Reads ../cmudict.dict. Never touches the network.
import { readFileSync, writeFileSync } from "node:fs";
import { spawnSync } from "node:child_process";
import { brotliCompressSync, brotliDecompressSync, constants, gunzipSync, gzipSync } from "node:zlib";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import { buildExceptions, parseCmudict, phoneEditDistance, samePhones, sameStressed } from "../../../src/speech/exceptions.ts";
import { decodeLexPack, encodeLexPack, type LexEntry } from "../../../src/speech/lexpack.ts";
import { sha256Hex } from "../../../src/speech/loader.ts";
import { resolveEntry, tableOf, type LexTable } from "../../../src/speech/pronounce.ts";
import { rulesPronounceStressed } from "../../../src/speech/rules.ts";

const here = dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const opt = (k: string): string | undefined => { const i = args.indexOf(k); return i >= 0 ? args[i + 1] : undefined; };
const DICT = join(here, "..", "cmudict.dict");
const CORE_TS = join(here, "..", "..", "..", "src", "speech", "core-pack.ts");

const raw = new Uint8Array(readFileSync(DICT));
const text = new TextDecoder().decode(raw);
const dict = parseCmudict(text);
const words = [...dict.keys()];

const gz = (b: Uint8Array) => new Uint8Array(gzipSync(b, { level: 9 }));
const br = (b: Uint8Array) => new Uint8Array(brotliCompressSync(b, { params: { [constants.BROTLI_PARAM_QUALITY]: 11, [constants.BROTLI_PARAM_LGWIN]: 24, [constants.BROTLI_PARAM_SIZE_HINT]: b.length } }));
const xzc = (b: Uint8Array) => new Uint8Array(spawnSync("xz", ["-9e", "-c", "-T1"], { input: b, maxBuffer: 1 << 28 }).stdout);
const unxz = (b: Uint8Array) => new Uint8Array(spawnSync("xz", ["-dc"], { input: b, maxBuffer: 1 << 28 }).stdout);
const median5 = (f: () => unknown): number => { const t: number[] = []; for (let i = 0; i < 5; i += 1) { const s = performance.now(); f(); t.push(performance.now() - s); } t.sort((a, b) => a - b); return t[2]!; };
const median5Async = async (f: () => Promise<unknown>): Promise<number> => { const t: number[] = []; for (let i = 0; i < 5; i += 1) { const s = performance.now(); await f(); t.push(performance.now() - s); } t.sort((a, b) => a - b); return t[2]!; };
async function streamGunzip(b: Uint8Array): Promise<Uint8Array> {
  return new Uint8Array(await new Response(new Blob([Uint8Array.from(b).buffer]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer());
}

interface Row { name: string; bytes: number; sha256: string; decodeMs: number; note?: string }
const rows: Row[] = [];
const row = (name: string, bytes: Uint8Array, decodeMs: number, note?: string) => rows.push({ name, bytes: bytes.length, sha256: sha256Hex(bytes), decodeMs: +decodeMs.toFixed(1), ...(note ? { note } : {}) });
const parseText = (b: Uint8Array) => parseCmudict(new TextDecoder().decode(b));

// (a) raw, (b) raw compressed, (c) custom pack of every word's first pronunciation -- skipped by --quick
const quick = args.includes("--quick");
function packRows(label: string, pack: Uint8Array) {
  row(`${label} packed`, pack, median5(() => decodeLexPack(pack)));
  const g = gz(pack), b = br(pack), x = xzc(pack);
  row(`${label} +gzip`, g, median5(() => decodeLexPack(new Uint8Array(gunzipSync(g)))));
  row(`${label} +brotli`, b, median5(() => decodeLexPack(new Uint8Array(brotliDecompressSync(b)))));
  row(`${label} +xz`, x, median5(() => decodeLexPack(unxz(x))), "xz CLI subprocess");
  return { g, b, x };
}
if (!quick) {
  row("a raw cmudict.dict", raw, median5(() => parseText(raw)), "parse to first-pron map");
  const rawGz = gz(raw), rawBr = br(raw), rawXz = xzc(raw);
  row("b gzip -9", rawGz, median5(() => parseText(new Uint8Array(gunzipSync(rawGz)))));
  row("b brotli q11 w24", rawBr, median5(() => parseText(new Uint8Array(brotliDecompressSync(rawBr)))));
  row("b xz -9e", rawXz, median5(() => parseText(unxz(rawXz))), "xz CLI subprocess");
  const fullEntries: LexEntry[] = words.map((w) => ({ word: w, phones: dict.get(w)! }));
  const fullPack = encodeLexPack(fullEntries);
  const fullC = packRows("c full 6-bit", fullPack);
  const fullPack8Gz = gz(encodeLexPack(fullEntries, { width: 8 }));
  row("c full 8-bit +gzip (comparison)", fullPack8Gz, median5(() => decodeLexPack(new Uint8Array(gunzipSync(fullPack8Gz)))));
  row("c full 6-bit +gzip via DecompressionStream", fullC.g, await median5Async(async () => decodeLexPack(await streamGunzip(fullC.g))), "shipped path");
}

// (d) exceptions only
const ex = buildExceptions(dict);
const exPack = encodeLexPack(ex.entries);
const exPack8 = encodeLexPack(ex.entries, { width: 8 });
if (!quick) {
  const exC = packRows("d exceptions 6-bit", exPack);
  const exC8 = packRows("d exceptions 8-bit", exPack8);
  row("d exceptions 6-bit +gzip via DecompressionStream", exC.g, await median5Async(async () => decodeLexPack(await streamGunzip(exC.g))), "shipped path");
  row("d exceptions 8-bit +gzip via DecompressionStream", exC8.g, await median5Async(async () => decodeLexPack(await streamGunzip(exC8.g))), "shipped path");
}

// exhaustive reproduction check (the test does the same)
const exTable = tableOf(decodeLexPack(exPack));
let reproduced = 0;
for (const w of words) {
  const e = exTable.get(w);
  const got = e ? resolveEntry(e) : rulesPronounceStressed(w);
  if (sameStressed(got, dict.get(w)!)) reproduced += 1;
}

// held-out word list: every 10th entry of the sorted dictionary
const sortedWords = [...words].sort();
let hN = 0, hOk = 0, hExact = 0, hEd = 0, hLen = 0;
for (let i = 0; i < sortedWords.length; i += 10) {
  const w = sortedWords[i]!, ref = dict.get(w)!, got = rulesPronounceStressed(w);
  hN += 1; if (samePhones(got, ref)) hOk += 1; if (sameStressed(got, ref)) hExact += 1;
  hEd += phoneEditDistance(got, ref); hLen += ref.length;
}

// core-pack size curve on the prototype corpus
interface Corpus { stats: Record<string, number>; train: [string, number][]; test: [string, number][] }
const corpusPath = opt("--corpus");
const curve: Record<string, unknown>[] = [];
let corpusStats: Record<string, unknown> | null = null;
const coreN = Number(opt("--core") ?? 0);
let coreWords: string[] = [];
let rankingSource = "";
if (corpusPath) {
  const corpus = JSON.parse(readFileSync(corpusPath, "utf8")) as Corpus;
  const freqPath = opt("--freq");
  const freq: [string, number][] = freqPath
    ? readFileSync(freqPath, "utf8").split("\n").filter((l) => l && !l.startsWith("#")).map((l) => { const [w, c] = l.split("\t"); return [w!, Number(c)]; })
    : corpus.train;
  const freqTotal = Number(opt("--freq-total") ?? freq.reduce((s, [, c]) => s + c, 0));
  const rankedCounts = freq.filter(([w]) => dict.has(w));
  const ranked = rankedCounts.map(([w]) => w);
  rankingSource = freqPath ?? "corpus train split";
  const testTotal = corpus.test.reduce((s, [, c]) => s + c, 0);
  const testInDict = corpus.test.filter(([w]) => dict.has(w));
  const inDictTokens = testInDict.reduce((s, [, c]) => s + c, 0);
  corpusStats = { ranking: rankingSource, rankingTypes: freq.length, rankingTypesInDict: ranked.length, rankingTotal: freqTotal, ...corpus.stats, trainTypes: corpus.train.length, trainTypesInDict: corpus.train.filter(([w]) => dict.has(w)).length, testTypes: corpus.test.length, testTokensInDict: inDictTokens, testInDictPct: +(100 * inDictTokens / testTotal).toFixed(2) };
  const accuracy = (table: LexTable | null) => {
    let ok = 0, ed = 0, len = 0;
    for (const [w, c] of testInDict) {
      const ref = dict.get(w)!, e = table?.get(w), got = e ? resolveEntry(e) : rulesPronounceStressed(w);
      if (samePhones(got, ref)) ok += c;
      ed += c * phoneEditDistance(got, ref); len += c * ref.length;
    }
    return { wordAccPct: +(100 * ok / inDictTokens).toFixed(2), perPct: +(100 * ed / len).toFixed(2) };
  };
  const rulesOnly = accuracy(null);
  curve.push({ n: 0, entries: 0, packBytes: 0, best: 0, coveragePct: 0, tier1: rulesOnly });
  for (const n of [5000, 10000, 20000, 50000]) {
    const top = ranked.slice(0, n);
    const set = new Set(top);
    const coreEx = buildExceptions(dict, top);
    const pack = encodeLexPack(coreEx.entries), pack8 = encodeLexPack(coreEx.entries, { width: 8 });
    const b64 = new TextEncoder().encode(Buffer.from(pack).toString("base64"));
    const sizes = { embeddedBase64Gzip: gz(b64).length, raw: pack.length, gzip: gz(pack).length, brotli: br(pack).length, xz: xzc(pack).length,
      raw8: pack8.length, gzip8: gz(pack8).length, brotli8: br(pack8).length, xz8: xzc(pack8).length };
    const covered = corpus.test.reduce((s, [w, c]) => s + (set.has(w) ? c : 0), 0);
    curve.push({ n, available: top.length, entries: coreEx.entries.length, full: coreEx.stats.full, stressOnly: coreEx.stats.stressOnly, sizes, best: Math.min(sizes.gzip, sizes.brotli, sizes.xz, sizes.gzip8, sizes.brotli8, sizes.xz8),
      coveragePct: +(100 * covered / testTotal).toFixed(2), rankingCoveragePct: +(100 * rankedCounts.slice(0, n).reduce((s, [, c]) => s + c, 0) / freqTotal).toFixed(2), tier1: accuracy(tableOf(coreEx.entries)), tier12: accuracy(exTable) });
  }
  if (coreN > 0) coreWords = ranked.slice(0, coreN);
}

const report = {
  source: { file: DICT, sha256: sha256Hex(raw), words: words.length },
  rows,
  exceptions: { ...ex.stats, reproduced, of: words.length },
  heldOut: { words: hN, rulesWordAccPct: +(100 * hOk / hN).toFixed(2), rulesExactWithStressPct: +(100 * hExact / hN).toFixed(2), rulesPerPct: +(100 * hEd / hLen).toFixed(2), withDictWordAccPct: 100 },
  corpus: corpusStats,
  curve,
};
console.log(JSON.stringify(report, null, 1));
const jsonOut = opt("--json");
if (jsonOut) writeFileSync(jsonOut, JSON.stringify(report, null, 1));

if (args.includes("--write-core")) {
  if (coreWords.length === 0) throw new Error("--write-core needs --corpus and --core N");
  const core = buildExceptions(dict, coreWords);
  const corePack = encodeLexPack(core.entries);
  const b64 = Buffer.from(corePack).toString("base64");
  const lines = b64.match(/.{1,120}/g)!.map((l) => `  "${l}",`).join("\n");
  writeFileSync(CORE_TS, `// GENERATED by packages/entity/dev-data/cmudict/tools/build-packs.ts --write-core; do not edit by hand.
//
// Tier 1's core exceptions pack: of the ${coreN} most frequent in-dictionary words of the frequency list
// ${rankingSource.includes("ngram") ? "dev-data/ngram/eng-1grams-top100k.tsv (Google Books Ngram Viewer English 1-grams, 20200217, CC BY 3.0;\n// see dev-data/ngram/ATTRIBUTION.md)" : "(prototype: local English prose; see the tool)"}, only those where the NRL rules disagree with CMUdict's first pronunciation:
// ${core.stats.full} full entries + ${core.stats.stressOnly} stress-only entries. Raw keel.lexpack@1 bytes (${corePack.length} B) as base64; the
// module itself is stored gzip'd by KeelHold, so the pack is not compressed twice. Derived from CMUdict
// (cmusphinx/cmudict ${"74790861f652b15e4ac49015a90074ad62a27690"}, BSD-2-Clause-style licence, Carnegie Mellon University; see
// dev-data/cmudict/LICENSE: redistribution must keep that notice).
//
// FULL_PACK_PIN is the tier-2 pack (every CMUdict word the rules get wrong, byte-aligned codes because it is stored
// gzip'd: 8-bit codes gzip smaller than 6-bit): the sha256 and length its decoded bytes must have. Its id is a
// placeholder (the content sha256) until the pack is published as a KeelHold object; the publish step replaces it
// with the object id. The pin is only valid with the rules this module ships.

import type { PackPin } from "./loader.ts";

export const CORE_PACK_WORDS = ${coreN};
export const CORE_PACK_SHA256 = "${sha256Hex(corePack)}";
export const CORE_PACK_BASE64 = [
${lines}
].join("");

export const FULL_PACK_PIN: PackPin = {
  id: "${sha256Hex(exPack8)}",
  sha256: "${sha256Hex(exPack8)}",
  byteLength: ${exPack8.length},
};
`);
  console.error(`wrote ${CORE_TS}: ${core.entries.length} entries, ${corePack.length} B raw, gzip ${gz(corePack).length} B, base64+gzip ${gz(new TextEncoder().encode(b64)).length} B`);
}
