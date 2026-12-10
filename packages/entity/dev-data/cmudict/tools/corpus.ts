// Dev tool (not shipped): build a prototype word-frequency corpus from English prose in local markdown files.
//   node corpus.ts <file-list.txt> <out.json>
// File list: one path per line. Exact-duplicate files are dropped (sha256 of content). Prose only: fenced and indented
// code, tables, HTML, headings' markup, inline code, URLs and lines that look like code or logs are removed; a kept line
// needs >= 6 words and mostly letters. Files are split by a hash of their content: 1 in 5 goes to the held-out test set.
// Only word counts are written (no text).
import { readFileSync, writeFileSync, statSync } from "node:fs";
import { createHash } from "node:crypto";
import { normalizeWords } from "../../../src/speech/normalize.ts";

const [listPath, outPath] = process.argv.slice(2);
if (!listPath || !outPath) throw new Error("usage: corpus.ts <file-list> <out.json>");
const files = readFileSync(listPath, "utf8").split("\n").filter(Boolean);
const seen = new Set<string>();
const train = new Map<string, number>(), test = new Map<string, number>();
const stats = { listed: files.length, unique: 0, trainFiles: 0, testFiles: 0, proseBytes: 0, trainTokens: 0, testTokens: 0 };

function prose(text: string): string[] {
  const out: string[] = [];
  let fenced = false;
  for (const raw of text.split("\n")) {
    if (/^\s*(```|~~~)/.test(raw)) { fenced = !fenced; continue; }
    if (fenced || /^( {4}|\t)/.test(raw) || /^\s*\|/.test(raw) || /^\s*</.test(raw)) continue;
    let line = raw.replace(/`[^`]*`/g, " ").replace(/\]\([^)]*\)/g, "]").replace(/https?:\/\/\S+/g, " ")
      .replace(/^\s*(#+|[-*+]|\d+\.|>)\s+/, "").replace(/[*_[\]]/g, "");
    if (/[{};=<>\\$]|=>|\(\)|\/\w+\/|\w+\.\w+\(|0x[0-9a-f]/i.test(line)) continue;
    const letters = (line.match(/[A-Za-z]/g) ?? []).length;
    if (letters < 0.7 * line.replace(/\s/g, "").length) continue;
    if (line.split(/\s+/).filter((w) => /^[A-Za-z][a-z']*[.,;:!?]?$/.test(w)).length < 6) continue;
    out.push(line);
  }
  return out;
}

for (const f of files) {
  let text: string;
  try { if (statSync(f).size > 2_000_000) continue; text = readFileSync(f, "utf8"); } catch { continue; }
  const h = createHash("sha256").update(text).digest();
  const key = h.toString("hex");
  if (seen.has(key)) continue;
  seen.add(key);
  stats.unique += 1;
  const lines = prose(text);
  if (lines.length === 0) continue;
  const isTest = h[0]! % 5 === 0;
  const target = isTest ? test : train;
  if (isTest) stats.testFiles += 1; else stats.trainFiles += 1;
  for (const l of lines) {
    stats.proseBytes += l.length + 1;
    for (const w of normalizeWords(l)) {
      target.set(w, (target.get(w) ?? 0) + 1);
      if (isTest) stats.testTokens += 1; else stats.trainTokens += 1;
    }
  }
}
const sorted = (m: Map<string, number>) => [...m].sort((a, b) => b[1] - a[1] || (a[0] < b[0] ? -1 : 1));
writeFileSync(outPath, JSON.stringify({ stats, train: sorted(train), test: sorted(test) }));
console.log(stats, "train types", train.size, "test types", test.size);
