// The pronouncer: word -> ARPAbet phones, composed from three tiers.
//
//   tier 1 (always present, ships in the module): the project lexicon, the core exceptions pack (the commonest words
//          whose rules output disagrees with CMUdict) and the NRL letter-to-sound rules.
//   tier 2 (pulled at runtime): the full exceptions pack, read through an injected KeelHold-shaped chunk source,
//          verified against a pinned sha256 and cached for the session by that sha256.
//   tier 3: if the pull rejects, times out or fails verification, nothing changes: tier 1 alone answers, silently.
//
// Lookup order: project lexicon > tier-2 pack (when loaded) > core pack > rules. pronounce() is synchronous and pure
// for a given set of loaded tiers, so lip-sync never waits on the network and behaves the same offline.

import { stripStress, isVowel } from "./arpabet.ts";
import { CORE_PACK_BASE64, CORE_PACK_SHA256, FULL_PACK_PIN } from "./core-pack.ts";
import { decodeLexPack, type LexEntry } from "./lexpack.ts";
import { PROJECT_LEXICON } from "./lexicon.ts";
import { readPackObject, sha256Hex, withTimeout, type PackChunkSource, type PackPin } from "./loader.ts";
import { normalizeText } from "./normalize.ts";
import { rulesPronounceStressed } from "./rules.ts";

export type PronunciationSource = "lexicon" | "pack" | "core" | "rules";
export type LexTable = ReadonlyMap<string, LexEntry>;

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/** Standard base64 (with or without padding) to bytes. */
export function fromBase64(text: string): Uint8Array {
  const clean = text.replace(/[\s=]/g, "");
  const out = new Uint8Array(Math.floor((clean.length * 3) / 4));
  let acc = 0, bits = 0, o = 0;
  for (let i = 0; i < clean.length; i += 1) {
    const v = B64.indexOf(clean[i]!);
    if (v < 0) throw new TypeError("Not base64.");
    acc = (acc << 6) | v; bits += 6;
    if (bits >= 8) { bits -= 8; out[o++] = (acc >> bits) & 0xff; }
  }
  return out;
}

export const tableOf = (entries: readonly LexEntry[]): LexTable => new Map(entries.map((e) => [e.word, e]));

let coreTable: LexTable | null = null;
/** The shipped core exceptions pack, decoded once (verified against its sha256 first). */
export function coreExceptions(): LexTable {
  if (coreTable) return coreTable;
  const bytes = fromBase64(CORE_PACK_BASE64);
  if (sha256Hex(bytes) !== CORE_PACK_SHA256) throw new Error("The shipped core pack does not match its sha256.");
  coreTable = tableOf(decodeLexPack(bytes));
  return coreTable;
}

// Session cache: decoded tier-2 tables by pack sha256, and in-flight reads so concurrent loads share one pull.
const sessionPacks = new Map<string, LexTable>();
const inflight = new Map<string, Promise<LexTable>>();
/** Forget every pulled pack (tests; a new session). */
export function clearPackCache(): void { sessionPacks.clear(); inflight.clear(); }

/** Apply a stress-only entry to the rules' phones (one digit per vowel). */
function withStress(phones: readonly string[], stress: readonly number[]): string[] | null {
  let v = 0;
  const out = phones.map((p) => (isVowel(p) ? `${stripStress(p)}${stress[v++] ?? -1}` : p));
  return v === stress.length ? out : null;
}

/** Resolve a pack entry against the rules (full entries stand alone; stress-only entries re-stress the rules). */
export function resolveEntry(entry: LexEntry): string[] {
  if (entry.phones) return [...entry.phones];
  const rules = rulesPronounceStressed(entry.word);
  return (entry.stress && withStress(rules, entry.stress)) ?? rules;
}

export interface LoadResult {
  readonly tier: 1 | 2;
  /** Why tier 2 is not in use (for logs; never thrown). */
  readonly reason?: string;
}

export interface PronouncedWord {
  readonly kind: "word";
  readonly text: string;
  readonly phones: readonly string[];
  readonly stressed: readonly string[];
  readonly source: PronunciationSource;
}
export type PronouncedToken = PronouncedWord | { readonly kind: "pause"; readonly pause: "short" | "long"; readonly mark: string };

export interface Pronouncer {
  /** Bare ARPAbet phonemes for one word (what the lip-sync needs). */
  pronounce(word: string): string[];
  /** Stressed ARPAbet (CMUdict form). */
  pronounceStressed(word: string): string[];
  /** Which tier answered. */
  sourceOf(word: string): PronunciationSource;
  /** Normalise subtitle text and pronounce every word; pauses pass through. */
  pronounceText(text: string): PronouncedToken[];
  /** Try to bring in tier 2. Never rejects: on any failure the pronouncer stays on tier 1. */
  loadPack(source: PackChunkSource, options?: { readonly pin?: PackPin; readonly timeoutMs?: number }): Promise<LoadResult>;
  readonly tier: 1 | 2;
}

export interface PronouncerOptions {
  /** Extra hand-authored words (stressed ARPAbet strings), merged over PROJECT_LEXICON. */
  readonly lexicon?: Readonly<Record<string, string>>;
  /** Replace the shipped core pack (tests, experiments). */
  readonly core?: LexTable;
}

export function createPronouncer(options: PronouncerOptions = {}): Pronouncer {
  const lexicon = new Map<string, readonly string[]>();
  for (const [w, p] of Object.entries({ ...PROJECT_LEXICON, ...options.lexicon })) lexicon.set(w.toLowerCase(), p.trim().split(/\s+/));
  const core = options.core ?? coreExceptions();
  let pack: LexTable | null = null;

  const lookup = (word: string): { stressed: string[]; source: PronunciationSource } => {
    const key = word.toLowerCase();
    const lex = lexicon.get(key);
    if (lex) return { stressed: [...lex], source: "lexicon" };
    const fromPack = pack?.get(key);
    if (fromPack) return { stressed: resolveEntry(fromPack), source: "pack" };
    const fromCore = core.get(key);
    if (fromCore) return { stressed: resolveEntry(fromCore), source: "core" };
    return { stressed: rulesPronounceStressed(key), source: "rules" };
  };

  const self: Pronouncer = {
    pronounce: (word) => lookup(word).stressed.map(stripStress),
    pronounceStressed: (word) => lookup(word).stressed,
    sourceOf: (word) => lookup(word).source,
    pronounceText: (text) => normalizeText(text).map((t) => {
      if (t.kind === "pause") return t;
      const { stressed, source } = lookup(t.text);
      return { kind: "word", text: t.text, phones: stressed.map(stripStress), stressed, source };
    }),
    async loadPack(source, { pin = FULL_PACK_PIN, timeoutMs = 3000 } = {}) {
      const key = pin.sha256.toLowerCase();
      const cached = sessionPacks.get(key);
      if (cached) { pack = cached; return { tier: 2 }; }
      let pending = inflight.get(key);
      if (!pending) {
        pending = readPackObject(source, pin).then((bytes) => tableOf(decodeLexPack(bytes)));
        inflight.set(key, pending);
        pending.then((t) => { sessionPacks.set(key, t); }, () => undefined).finally(() => { inflight.delete(key); });
      }
      try {
        pack = await withTimeout(pending, timeoutMs);
        return { tier: 2 };
      } catch (error) {
        return { tier: 1, reason: error instanceof Error ? error.message : String(error) };
      }
    },
    get tier() { return pack ? 2 : 1; },
  };
  return self;
}
