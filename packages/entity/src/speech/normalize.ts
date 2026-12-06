// Subtitle text -> word tokens and pause markers. Lowercases, strips punctuation (apostrophes inside words stay), spells
// numbers (integers to 999,999,999, decimals digit by digit, ordinals 1st/2nd/...), expands mr / mrs / ms / dr / st and
// & / %, and turns , ; : (and dashes) into short pauses and . ! ? (and ellipses) into long ones. Deterministic.

export type SpeechToken =
  | { readonly kind: "word"; readonly text: string }
  | { readonly kind: "pause"; readonly pause: "short" | "long"; readonly mark: string };

const ONES = ["zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve",
  "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"];
const TENS = ["", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"];
const SCALES: ReadonlyArray<readonly [number, string]> = [[1_000_000_000, "billion"], [1_000_000, "million"], [1_000, "thousand"]];

/** An integer 0..999,999,999,999 as words ("1984" -> ["one", "thousand", "nine", "hundred", "eighty", "four"]). */
export function numberWords(n: number): string[] {
  if (!Number.isSafeInteger(n) || n < 0 || n >= 1e12) throw new RangeError(`numberWords: ${n} is out of range.`);
  if (n < 20) return [ONES[n]!];
  const out: string[] = [];
  let rest = n;
  for (const [size, name] of SCALES) {
    if (rest >= size) { out.push(...numberWords(Math.floor(rest / size)), name); rest %= size; }
  }
  if (rest >= 100) { out.push(ONES[Math.floor(rest / 100)]!, "hundred"); rest %= 100; }
  if (rest >= 20) { out.push(TENS[Math.floor(rest / 10)]!); rest %= 10; if (rest > 0) out.push(ONES[rest]!); }
  else if (rest > 0) out.push(ONES[rest]!);
  return out;
}

const ORDINAL_WORDS: Readonly<Record<string, string>> = {
  one: "first", two: "second", three: "third", five: "fifth", eight: "eighth", nine: "ninth", twelve: "twelfth",
};

function ordinal(words: string[]): string[] {
  const last = words[words.length - 1]!;
  const head = words.slice(0, -1);
  const special = ORDINAL_WORDS[last];
  if (special) return [...head, special];
  if (last.endsWith("y")) return [...head, `${last.slice(0, -1)}ieth`];
  return [...head, `${last}th`];
}

const ABBREVIATIONS: Readonly<Record<string, string>> = { mr: "mister", mrs: "missus", ms: "miz", dr: "doctor" };
const SHORT_MARKS = new Set([",", ";", ":", "—", "–"]);
const LONG_MARKS = new Set([".", "!", "?", "…"]);

// numbers (with thousands commas, decimals, ordinal suffix) | words with inner apostrophes | & % | punctuation
const TOKEN = /(\d{1,3}(?:,\d{3})+|\d+)(\.\d+)?(st|nd|rd|th)?|([A-Za-z]+(?:'[A-Za-z]+)*)|([&%])|(\.\.\.|[,;:.!?…—–]|\s-+\s)/g;

/** Normalise subtitle text into words and pauses. Consecutive pauses merge into the longest one. */
export function normalizeText(text: string): SpeechToken[] {
  const src = text.replace(/[‘’ʼ]/g, "'");
  const out: SpeechToken[] = [];
  const pushPause = (pause: "short" | "long", mark: string): void => {
    if (out.length === 0) return; // nothing to pause after
    const last = out[out.length - 1]!;
    if (last.kind === "pause") {
      if (last.pause === "short" && pause === "long") out[out.length - 1] = { kind: "pause", pause, mark };
      return;
    }
    out.push({ kind: "pause", pause, mark });
  };
  const words = (...ws: string[]): void => { for (const w of ws) out.push({ kind: "word", text: w }); };
  TOKEN.lastIndex = 0;
  let skipDotAt = -1;
  for (let m = TOKEN.exec(src); m !== null; m = TOKEN.exec(src)) {
    const [, intPart, frac, ord, word, sym, punct] = m;
    if (intPart !== undefined) {
      const n = Number(intPart.replace(/,/g, ""));
      const spelled = n < 1e12 ? numberWords(n) : [...intPart.replace(/,/g, "")].map((d) => ONES[Number(d)]!);
      if (ord !== undefined && frac === undefined) words(...ordinal(spelled));
      else {
        words(...spelled);
        if (frac !== undefined) words("point", ...[...frac.slice(1)].map((d) => ONES[Number(d)]!));
      }
    } else if (word !== undefined) {
      const lower = word.toLowerCase();
      const end = m.index + word.length;
      const dotted = src[end] === ".";
      const expanded = ABBREVIATIONS[lower];
      if (expanded !== undefined) { words(expanded); if (dotted) skipDotAt = end; }
      else if (lower === "st" && (dotted || /^\s/.test(src.slice(end, end + 1)))) {
        // "Main St." -> street (a capitalised word directly before); "St. John" -> saint (a capitalised word after)
        const before = /[A-Z][a-z]*\s+$/.test(src.slice(Math.max(0, m.index - 40), m.index));
        const after = src.slice(end + (dotted ? 1 : 0)).match(/^\s*([A-Za-z])/);
        const saint = !before && after !== null && /[A-Z]/.test(after[1]!);
        words(saint ? "saint" : "street");
        if (dotted && saint) skipDotAt = end;
      } else words(lower);
    } else if (sym !== undefined) words(sym === "&" ? "and" : "percent");
    else if (punct !== undefined) {
      if (m.index === skipDotAt) continue;
      const mark = punct.trim();
      if (mark === "..." || LONG_MARKS.has(mark)) pushPause("long", mark);
      else if (SHORT_MARKS.has(mark) || mark.startsWith("-")) pushPause("short", mark.startsWith("-") ? "-" : mark);
    }
  }
  return out;
}

/** Just the words of normalizeText. */
export const normalizeWords = (text: string): string[] =>
  normalizeText(text).flatMap((t) => (t.kind === "word" ? [t.text] : []));
