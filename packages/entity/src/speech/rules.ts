// Tier 1 letter-to-sound: the NRL rules (nrl-rules.ts) run over a word, then a fixed stress pass. Pure, synchronous and
// deterministic: the same word always gives the same phones, with or without any pack loaded.

import { NRL_RULES, type NrlRule } from "./nrl-rules.ts";
import { isVowel, stripStress } from "./arpabet.ts";

const VOWEL_LETTERS = "AEIOU";
const VOICED = "BDVGJLMNRWZ";
const FRONT = "EIY";

const isVowelLetter = (c: string | undefined): boolean => c !== undefined && c !== "" && VOWEL_LETTERS.includes(c);
const isConsonantLetter = (c: string | undefined): boolean => c !== undefined && c >= "A" && c <= "Z" && !VOWEL_LETTERS.includes(c);

/** Does `pattern` match the text ending just before `end` (scanning right to left)? */
function leftMatch(pattern: string, text: string, end: number): boolean {
  let t = end - 1;
  for (let p = pattern.length - 1; p >= 0; p -= 1) {
    const sym = pattern[p]!;
    switch (sym) {
      case "#":
        if (!isVowelLetter(text[t])) return false;
        t -= 1;
        while (isVowelLetter(text[t])) t -= 1;
        break;
      case ":":
        while (isConsonantLetter(text[t])) t -= 1;
        break;
      case "^":
        if (!isConsonantLetter(text[t])) return false;
        t -= 1;
        break;
      case ".":
        if (text[t] === undefined || !VOICED.includes(text[t]!)) return false;
        t -= 1;
        break;
      case "+":
        if (text[t] === undefined || !FRONT.includes(text[t]!)) return false;
        t -= 1;
        break;
      default:
        if (text[t] !== sym) return false;
        t -= 1;
    }
  }
  return true;
}

/** Does `pattern` match the text starting at `start` (scanning left to right)? */
function rightMatch(pattern: string, text: string, start: number): boolean {
  let t = start;
  for (let p = 0; p < pattern.length; p += 1) {
    const sym = pattern[p]!;
    switch (sym) {
      case "#":
        if (!isVowelLetter(text[t])) return false;
        t += 1;
        while (isVowelLetter(text[t])) t += 1;
        break;
      case ":":
        while (isConsonantLetter(text[t])) t += 1;
        break;
      case "^":
        if (!isConsonantLetter(text[t])) return false;
        t += 1;
        break;
      case ".":
        if (text[t] === undefined || !VOICED.includes(text[t]!)) return false;
        t += 1;
        break;
      case "+":
        if (text[t] === undefined || !FRONT.includes(text[t]!)) return false;
        t += 1;
        break;
      case "%": {
        // ER, E, ES, ED, ING, ELY
        if (text[t] === "E") {
          t += 1;
          if (text[t] === "L" && text[t + 1] === "Y") t += 2;
          else if (text[t] === "R" || text[t] === "S" || text[t] === "D") t += 1;
        } else if (text[t] === "I" && text[t + 1] === "N" && text[t + 2] === "G") t += 3;
        else return false;
        break;
      }
      default:
        if (text[t] !== sym) return false;
        t += 1;
    }
  }
  return true;
}

function translateRun(run: string, out: string[]): void {
  const text = ` ${run} `;
  let i = 1;
  const end = text.length - 1;
  while (i < end) {
    const rules: readonly NrlRule[] | undefined = NRL_RULES[text[i]!];
    let advanced = false;
    if (rules) {
      for (const [left, match, right, phones] of rules) {
        if (!text.startsWith(match, i)) continue;
        if (!leftMatch(left, text, i)) continue;
        if (!rightMatch(right, text, i + match.length)) continue;
        if (phones !== "") for (const p of phones.split(" ")) out.push(p);
        i += match.length;
        advanced = true;
        break;
      }
    }
    if (!advanced) i += 1; // a letter no rule covers is silent
  }
}

/**
 * Stress pass over the rules' phones. The NRL output marks only schwa (AH0); every other vowel gets 0 except the first
 * full vowel, which gets 1 (if a word has only schwas, its first schwa gets 1). Fixed and simple on purpose: the packs
 * store any word whose CMUdict stress differs.
 */
export function assignStress(phones: readonly string[]): string[] {
  const firstFull = phones.findIndex((p) => isVowel(p) && p !== "AH0");
  const primary = firstFull >= 0 ? firstFull : phones.findIndex((p) => isVowel(p));
  return phones.map((p, i) => (isVowel(p) ? `${stripStress(p)}${i === primary ? 1 : 0}` : p));
}

/** The letter runs the rules see: A-Z and apostrophes; anything else separates runs. */
export function letterRuns(word: string): string[] {
  return word.toUpperCase().split(/[^A-Z']+/).filter((r) => /[A-Z]/.test(r));
}

/** Rules alone, stressed ARPAbet (e.g. "cat" -> ["K", "AE1", "T"]). */
export function rulesPronounceStressed(word: string): string[] {
  const out: string[] = [];
  for (const run of letterRuns(word)) {
    const part: string[] = [];
    translateRun(run, part);
    out.push(...assignStress(part));
  }
  return out;
}

/** Rules alone, bare phonemes (no stress digits). */
export function rulesPronounce(word: string): string[] {
  return rulesPronounceStressed(word).map(stripStress);
}
