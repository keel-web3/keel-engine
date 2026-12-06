// Lip-sync from subtitles (pairing/speech/DESIGN.md §3.1, §3.3): a subtitle line and its cue window -> timed phones ->
// articulatory channels with coarticulation -> per-frame mouth targets (and a 15-viseme label for debugging).
//   timeSubtitle: Klatt-style inherent durations (stress, phrase-final lengthening, pauses) scaled to fit the cue window
//                 (scale clamped 0.6-1.6; a line that cannot fit is centred and overruns honestly, never squashed)
//   articulate:   Cohen-Massaro dominance blending per channel, then the hard constraints: P/B/M close the lips and
//                 F/V tuck the lower lip for their whole central half, whatever the neighbours
// Pure functions of (text, window): no audio, no network. The voice-track (audio) path is not built yet.
import { isVowel, stressOf, stripStress } from "./arpabet.ts";
import type { PronouncedToken } from "./pronounce.ts";

export interface TimedPhone {
  readonly phone: string;
  readonly stress: number;
  /** seconds */
  readonly t0: number;
  readonly t1: number;
  /** index of the word in the line (-1: a pause) */
  readonly word: number;
}

/** Inherent durations (ms), after Klatt 1979 (Table I, stressed, in a sentence); the planning values for the fit. */
const DUR: Record<string, number> = {
  AA: 240, AE: 230, AH: 140, AO: 240, AW: 260, AY: 250, EH: 150, ER: 180, EY: 190, IH: 135, IY: 155, OW: 220, OY: 280, UH: 160, UW: 210,
  B: 85, CH: 135, D: 75, DH: 50, F: 100, G: 80, HH: 80, JH: 105, K: 80, L: 80, M: 70, N: 60, NG: 95, P: 90, R: 80, S: 105, SH: 125, T: 75, TH: 90, V: 60, W: 80, Y: 80, Z: 75, ZH: 70,
};
const PAUSE = { short: 0.15, long: 0.35 } as const;
export const FIT_SCALE = { lo: 0.6, hi: 1.6 } as const;

/** Time a pronounced line into its cue window [start, end] (s). */
export function timeSubtitle(tokens: readonly PronouncedToken[], window: { readonly start: number; readonly end: number }): TimedPhone[] {
  // raw durations
  const raw: { phone: string; stress: number; d: number; word: number; pause: boolean }[] = [];
  let w = -1;
  const words = tokens.filter((t) => t.kind === "word").length;
  for (const t of tokens) {
    if (t.kind === "pause") { raw.push({ phone: "SIL", stress: 0, d: PAUSE[t.pause], word: -1, pause: true }); continue; }
    w++;
    const ph = t.stressed.length ? t.stressed : t.phones;
    const lastV = ph.reduce((k, p, i) => (isVowel(p) ? i : k), -1);
    ph.forEach((p, i) => {
      const b = stripStress(p), s = isVowel(p) ? stressOf(p) : 0;
      let d = (DUR[b] ?? 80) / 1000;
      if (isVowel(p) && s === 0) d *= 0.6;                 // unstressed vowels shorten
      if (i >= lastV && (w === words - 1 || nextIsPause(tokens, t))) d *= 1.4;   // phrase-final lengthening
      raw.push({ phone: b, stress: s, d, word: w, pause: false });
    });
  }
  // drop a trailing pause (the cue ends there)
  while (raw.length && raw[raw.length - 1]!.pause) raw.pop();
  const total = raw.reduce((s, r) => s + r.d, 0), span = Math.max(0, window.end - window.start);
  const k = total > 0 ? Math.min(FIT_SCALE.hi, Math.max(FIT_SCALE.lo, span / total)) : 1;
  const used = total * k;
  let t = window.start + (span - used) / 2;   // centred when the scale clamps (an overrun shows, it is not hidden)
  return raw.map((r) => { const t0 = t; t += r.d * k; return { phone: r.phone, stress: r.stress, t0, t1: t, word: r.word }; });
}
function nextIsPause(tokens: readonly PronouncedToken[], t: PronouncedToken): boolean {
  const i = tokens.indexOf(t);
  const n = tokens[i + 1];
  return !!n && n.kind === "pause";
}

// ---------------------------------------------------------------------------------------------- the articulation
/** The articulatory channels (0..1). jaw: a fraction of the speech opening (MOUTH_LIMITS.speechOpening, 15 mm at the
 *  incisors); lipOpen: the lips' own parting beyond the jaw; round / spread: the corners in and forward / out; close:
 *  the lips pressed together; tuck: the lower lip under the upper incisors; tongueTip / tongueBack: raised. */
export const CHANNELS = ["jaw", "round", "spread", "close", "tuck", "tongueTip", "tongueBack"] as const;
export type Channel = (typeof CHANNELS)[number];
export type Pose = Record<Channel, number>;

type T = Partial<Pose>;
/** per phone: the targets, and how strongly it holds each (dominance alpha; vowels hold the jaw, consonants their place) */
const TARGET: Record<string, T> = {
  AA: { jaw: 0.9 }, AE: { jaw: 0.75, spread: 0.3 }, AH: { jaw: 0.55 }, AO: { jaw: 0.7, round: 0.5 }, EH: { jaw: 0.5, spread: 0.3 },
  ER: { jaw: 0.3, round: 0.45, tongueTip: 0.4 }, IH: { jaw: 0.3, spread: 0.4 }, IY: { jaw: 0.2, spread: 0.7 }, UH: { jaw: 0.3, round: 0.6, tongueBack: 0.4 },
  UW: { jaw: 0.2, round: 0.9, tongueBack: 0.6 },
  P: { jaw: 0.05, close: 1 }, B: { jaw: 0.05, close: 1 }, M: { jaw: 0.05, close: 1 },
  F: { jaw: 0.12, tuck: 1 }, V: { jaw: 0.12, tuck: 1 },
  TH: { jaw: 0.25, tongueTip: 1 }, DH: { jaw: 0.25, tongueTip: 1 },
  T: { jaw: 0.2, tongueTip: 1 }, D: { jaw: 0.2, tongueTip: 1 }, N: { jaw: 0.2, tongueTip: 1 }, L: { jaw: 0.25, tongueTip: 1 },
  S: { jaw: 0.1, spread: 0.4, tongueTip: 0.8 }, Z: { jaw: 0.1, spread: 0.4, tongueTip: 0.8 },
  SH: { jaw: 0.15, round: 0.6, tongueTip: 0.6 }, ZH: { jaw: 0.15, round: 0.6, tongueTip: 0.6 }, CH: { jaw: 0.15, round: 0.55, tongueTip: 0.8 }, JH: { jaw: 0.15, round: 0.55, tongueTip: 0.8 },
  K: { jaw: 0.3, tongueBack: 1 }, G: { jaw: 0.3, tongueBack: 1 }, NG: { jaw: 0.25, tongueBack: 1 },
  R: { jaw: 0.25, round: 0.45 }, W: { jaw: 0.15, round: 1 }, Y: { jaw: 0.2, spread: 0.5 }, HH: {},
  SIL: { jaw: 0, round: 0, spread: 0, close: 0.3, tuck: 0, tongueTip: 0, tongueBack: 0 },
};
/** diphthongs: two targets, at 30 % and 80 % of the vowel */
const DIPH: Record<string, [string, string]> = { AY: ["AA", "IY"], AW: ["AA", "UW"], EY: ["EH", "IY"], OW: ["AO", "UW"], OY: ["AO", "IY"] };
/** dominance: alpha per channel when the phone sets it (consonants dominate their own channel; HH sets nothing, so it
 *  takes its neighbours' shape) and theta (1/s: how fast it fades with distance from the segment's centre) */
const ALPHA_SET = 1, ALPHA_UNSET = 0.04, THETA_V = 14, THETA_C = 22;

export interface Key { readonly t: number; readonly half: number; readonly target: T; readonly vowel: boolean; readonly phone: string }
function keys(phones: readonly TimedPhone[]): Key[] {
  const out: Key[] = [];
  for (const p of phones) {
    const d = p.t1 - p.t0, dip = DIPH[p.phone];
    if (dip) { out.push({ t: p.t0 + 0.3 * d, half: 0.25 * d, target: TARGET[dip[0]]!, vowel: true, phone: p.phone }, { t: p.t0 + 0.8 * d, half: 0.25 * d, target: TARGET[dip[1]]!, vowel: true, phone: p.phone }); continue; }
    out.push({ t: (p.t0 + p.t1) / 2, half: d / 2, target: TARGET[p.phone] ?? {}, vowel: isVowel(p.phone), phone: p.phone });
  }
  return out;
}
const REST: Pose = { jaw: 0, round: 0, spread: 0, close: 0.3, tuck: 0, tongueTip: 0, tongueBack: 0 };

/** The mouth's pose at time t (s) for a timed line: coarticulated, then the hard constraints. Before the first phone
 *  and after the last the mouth eases to rest over 120 ms. */
export function articulate(phones: readonly TimedPhone[], t: number, pre: Key[] = keys(phones)): Pose {
  const out = { ...REST };
  if (!pre.length) return out;
  for (const c of CHANNELS) {
    let num = 0, den = 0;
    for (const k of pre) {
      const v = k.target[c];
      const a = v === undefined ? ALPHA_UNSET : ALPHA_SET;
      const th = k.vowel ? THETA_V : THETA_C;
      const dist = Math.max(0, Math.abs(t - k.t) - k.half * 0.5);   // full strength over the segment's central half
      const D = a * Math.exp(-th * dist);
      num += D * (v ?? REST[c]); den += D;
    }
    // the rest pose holds outside the line
    const first = pre[0]!.t - pre[0]!.half, last = pre[pre.length - 1]!.t + pre[pre.length - 1]!.half;
    const away = t < first ? first - t : t > last ? t - last : 0;
    const Dr = away > 0 ? Math.min(1, away / 0.12) * 4 : 0;
    num += Dr * REST[c]; den += Dr;
    out[c] = den > 0 ? num / den : REST[c];
  }
  // hard constraints: closure and tuck over the central half of their own segment
  for (const p of phones) {
    const c = (p.t0 + p.t1) / 2, h = (p.t1 - p.t0) / 4;
    if (Math.abs(t - c) > h) continue;
    if (p.phone === "P" || p.phone === "B" || p.phone === "M") { out.close = 1; out.jaw = Math.min(out.jaw, 0.08); out.tuck = 0; }
    if (p.phone === "F" || p.phone === "V") { out.tuck = 1; out.close = 0; out.jaw = Math.min(out.jaw, 0.2); }
  }
  return out;
}

/** The 15 visemes (Disney/Preston Blair-style groups as used by most lip-sync tools): a debugging label per phone. */
export const VISEME_OF: Record<string, string> = {
  SIL: "sil", P: "PP", B: "PP", M: "PP", F: "FF", V: "FF", TH: "TH", DH: "TH", T: "DD", D: "DD", K: "kk", G: "kk", NG: "kk",
  CH: "CH", JH: "CH", SH: "CH", ZH: "CH", S: "SS", Z: "SS", N: "nn", L: "nn", R: "RR", W: "OU", Y: "ih", HH: "aa",
  AA: "aa", AE: "aa", AH: "aa", AW: "aa", AY: "aa", EH: "E", EY: "E", ER: "RR", IH: "ih", IY: "ih", AO: "oh", OW: "oh", OY: "oh", UH: "OU", UW: "OU",
};
export function visemeAt(phones: readonly TimedPhone[], t: number): string {
  for (const p of phones) if (t >= p.t0 && t < p.t1) return VISEME_OF[p.phone] ?? "sil";
  return "sil";
}

/** A whole line, sampled at fps: the poses and viseme labels per frame from the window's start to its end. */
export function speechTrack(phones: readonly TimedPhone[], window: { readonly start: number; readonly end: number }, fps = 30): { t: number; pose: Pose; viseme: string }[] {
  const pre = keys(phones), out: { t: number; pose: Pose; viseme: string }[] = [];
  const n = Math.max(1, Math.round((window.end - window.start) * fps));
  for (let i = 0; i <= n; i++) { const t = window.start + i / fps; out.push({ t, pose: articulate(phones, t, pre), viseme: visemeAt(phones, t) }); }
  return out;
}
