// Building exceptions packs from a pronouncing dictionary: keep only the words where the rules (rules.ts) are wrong.
// Phones are compared without stress; a word whose phones agree but whose stress differs keeps a stress-only entry so
// rules + pack reproduce the dictionary's first pronunciation exactly. Pure; used by the dev tools and tests.

import { isVowel, stressOf, stripStress } from "./arpabet.ts";
import type { LexEntry } from "./lexpack.ts";
import { rulesPronounceStressed } from "./rules.ts";

/** Parse CMUdict text: first (canonical) pronunciation per word, comments dropped, order kept. */
export function parseCmudict(text: string): Map<string, string[]> {
  const out = new Map<string, string[]>();
  for (const raw of text.split("\n")) {
    const line = raw.replace(/#.*$/, "").trim();
    if (!line) continue;
    const parts = line.split(/\s+/);
    const head = parts[0]!;
    if (/\(\d+\)$/.test(head)) continue; // an alternate pronunciation
    if (!out.has(head)) out.set(head, parts.slice(1));
  }
  return out;
}

export const samePhones = (a: readonly string[], b: readonly string[]): boolean =>
  a.length === b.length && a.every((p, i) => stripStress(p) === stripStress(b[i]!));

export const sameStressed = (a: readonly string[], b: readonly string[]): boolean =>
  a.length === b.length && a.every((p, i) => p === b[i]);

/** The exceptions entry for one word, or null when the rules already give `phones` exactly. */
export function exceptionFor(word: string, phones: readonly string[], rules: readonly string[] = rulesPronounceStressed(word)): LexEntry | null {
  if (!samePhones(rules, phones)) return { word, phones: [...phones] };
  if (sameStressed(rules, phones)) return null;
  return { word, stress: phones.filter((p) => isVowel(p)).map(stressOf) };
}

export interface ExceptionStats { readonly words: number; readonly full: number; readonly stressOnly: number; readonly exact: number }

/** Exceptions for a whole dictionary (or any subset of its words). */
export function buildExceptions(dict: ReadonlyMap<string, readonly string[]>, words: Iterable<string> = dict.keys()): { entries: LexEntry[]; stats: ExceptionStats } {
  const entries: LexEntry[] = [];
  let n = 0, full = 0, stressOnly = 0;
  for (const w of words) {
    const phones = dict.get(w);
    if (!phones) continue;
    n += 1;
    const e = exceptionFor(w, phones);
    if (!e) continue;
    entries.push(e);
    if (e.phones) full += 1; else stressOnly += 1;
  }
  return { entries, stats: { words: n, full, stressOnly, exact: n - full - stressOnly } };
}

/** Levenshtein distance over phone tokens (stress ignored). */
export function phoneEditDistance(a: readonly string[], b: readonly string[]): number {
  const x = a.map(stripStress), y = b.map(stripStress);
  let prev = Array.from({ length: y.length + 1 }, (_, j) => j);
  for (let i = 1; i <= x.length; i += 1) {
    const cur = [i];
    for (let j = 1; j <= y.length; j += 1) cur[j] = Math.min(prev[j]! + 1, cur[j - 1]! + 1, prev[j - 1]! + (x[i - 1] === y[j - 1] ? 0 : 1));
    prev = cur;
  }
  return prev[y.length]!;
}
