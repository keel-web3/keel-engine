// ARPAbet as CMUdict writes it: 39 phonemes (24 consonants, 15 vowels); vowels carry a stress digit (0 none, 1 primary,
// 2 secondary). The lip-sync only needs the bare phonemes; the stressed form is kept so packs reproduce CMUdict exactly.

export const CONSONANTS = [
  "B", "CH", "D", "DH", "F", "G", "HH", "JH", "K", "L", "M", "N", "NG", "P", "R", "S", "SH", "T", "TH", "V", "W", "Y", "Z", "ZH",
] as const;
export const VOWELS = ["AA", "AE", "AH", "AO", "AW", "AY", "EH", "ER", "EY", "IH", "IY", "OW", "OY", "UH", "UW"] as const;

export type Consonant = (typeof CONSONANTS)[number];
export type Vowel = (typeof VOWELS)[number];
export type Phoneme = Consonant | Vowel;

const VOWEL_SET: ReadonlySet<string> = new Set(VOWELS);
const PHONE_SET: ReadonlySet<string> = new Set([...CONSONANTS, ...VOWELS]);

export const isVowel = (phone: string): boolean => VOWEL_SET.has(stripStress(phone));
export const isPhoneme = (phone: string): boolean => PHONE_SET.has(phone);

/** "AH0" -> "AH"; consonants pass through. */
export function stripStress(phone: string): string {
  const last = phone.charCodeAt(phone.length - 1);
  return last >= 48 && last <= 57 ? phone.slice(0, -1) : phone;
}

/** The stress digit of a vowel ("EY1" -> 1), or -1 for a consonant / unstressed-unknown token. */
export function stressOf(phone: string): number {
  const last = phone.charCodeAt(phone.length - 1);
  return last >= 48 && last <= 50 ? last - 48 : -1;
}

// ---- 6-bit phone codes ------------------------------------------------------------------------------------------
// 0        end of entry
// 1..24    consonants (CONSONANTS order)
// 25..39   vowels, stress 0 (VOWELS order)
// 40..54   vowels, stress 1
// 55..62   vowels, stress 2, for the eight commonest secondary-stressed vowels in CMUdict (V2_DIRECT)
// 63       escape: followed by a stress-0 vowel code means that vowel with stress 2; followed by 0 at the start of an
//          entry marks a stress-only entry (its codes are stress+1 per vowel, then 0).

export const CODE_END = 0;
export const CODE_ESCAPE = 63;
const C_BASE = 1;
const V0_BASE = 25;
const V1_BASE = 40;
const V2_BASE = 55;
/** Ordered by count of secondary stress in CMUdict (IH2 4057 ... OW2 2311). */
export const V2_DIRECT: readonly Vowel[] = ["IH", "EH", "AE", "AY", "EY", "AA", "IY", "OW"];

const V2_DIRECT_INDEX = new Map<string, number>(V2_DIRECT.map((v, i) => [v, i]));
const CONSONANT_INDEX = new Map<string, number>(CONSONANTS.map((c, i) => [c, i]));
const VOWEL_INDEX = new Map<string, number>(VOWELS.map((v, i) => [v, i]));

/** Codes for one stressed phone (1 or 2 codes). Throws on a token outside the inventory. */
export function phoneCodes(phone: string): readonly number[] {
  const c = CONSONANT_INDEX.get(phone);
  if (c !== undefined) return [C_BASE + c];
  const stress = stressOf(phone);
  const v = VOWEL_INDEX.get(stripStress(phone));
  if (v === undefined || stress < 0) throw new RangeError(`Not a stressed ARPAbet phone: "${phone}".`);
  if (stress === 0) return [V0_BASE + v];
  if (stress === 1) return [V1_BASE + v];
  const direct = V2_DIRECT_INDEX.get(stripStress(phone));
  return direct === undefined ? [CODE_ESCAPE, V0_BASE + v] : [V2_BASE + direct];
}

/** The phone a single (non-escape) code stands for. */
export function codePhone(code: number): string {
  if (code >= C_BASE && code < V0_BASE) return CONSONANTS[code - C_BASE]!;
  if (code >= V0_BASE && code < V1_BASE) return `${VOWELS[code - V0_BASE]!}0`;
  if (code >= V1_BASE && code < V2_BASE) return `${VOWELS[code - V1_BASE]!}1`;
  if (code >= V2_BASE && code < CODE_ESCAPE) return `${V2_DIRECT[code - V2_BASE]!}2`;
  throw new RangeError(`Bad phone code ${code}.`);
}

/** The stress-2 phone for an escaped stress-0 vowel code. */
export function escapedPhone(code: number): string {
  if (code < V0_BASE || code >= V1_BASE) throw new RangeError(`Bad escaped phone code ${code}.`);
  return `${VOWELS[code - V0_BASE]!}2`;
}
