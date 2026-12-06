// speech/lipsync: the subtitle path end to end on the test line: timing fits the cue, bilabials close on time, F/V tuck,
// rounding on W/UW, the jaw opens on open vowels, the mouth rests outside the cue, and it is a pure function.
import assert from "node:assert/strict";
import test from "node:test";
import { articulate, createPronouncer, speechTrack, timeSubtitle } from "../src/speech/index.ts";

const LINE = "Buckle up. Five quick miles through the city, then we're home.";
const CUE = { start: 1.0, end: 4.6 };
const P = createPronouncer();
const phones = timeSubtitle(P.pronounceText(LINE), CUE);

test("lipsync timing: the line fills its cue window, phones in order, no gaps", () => {
  assert.ok(Math.abs(phones[0]!.t0 - CUE.start) < 1e-9 && Math.abs(phones[phones.length - 1]!.t1 - CUE.end) < 1e-9);
  for (let i = 1; i < phones.length; i++) assert.ok(Math.abs(phones[i]!.t0 - phones[i - 1]!.t1) < 1e-12);
  assert.deepEqual(phones.filter((p) => p.phone === "M").length, 2);   // miles, home
});

test("lipsync timing: a cue too short clamps the scale and centres the overrun", () => {
  const ph = timeSubtitle(P.pronounceText(LINE), { start: 0, end: 1 });
  const used = ph[ph.length - 1]!.t1 - ph[0]!.t0;
  assert.ok(used > 1 && Math.abs(ph[0]!.t0 + ph[ph.length - 1]!.t1 - 1) < 1e-9, `${used}`);
});

test("lipsync: P/B/M close the lips at their centre, F/V tuck, W/UW round, AA/AY open the jaw", () => {
  for (const p of phones) {
    const c = (p.t0 + p.t1) / 2, a = articulate(phones, c);
    if ("PBM".includes(p.phone) && p.phone.length === 1) { assert.equal(a.close, 1, p.phone); assert.ok(a.jaw <= 0.08); }
    if (p.phone === "F" || p.phone === "V") assert.equal(a.tuck, 1);
    if (p.phone === "W" || p.phone === "UW") assert.ok(a.round > 0.6, `${p.phone} ${a.round}`);
    if (p.phone === "AY") assert.ok(a.jaw > 0.5, `AY ${a.jaw}`);
  }
});

test("lipsync: the mouth rests before and after the cue; the track is a pure function", () => {
  const before = articulate(phones, CUE.start - 0.5), after = articulate(phones, CUE.end + 0.5);
  assert.ok(before.jaw < 0.02 && after.jaw < 0.02);
  assert.deepEqual(speechTrack(phones, CUE, 30), speechTrack(timeSubtitle(P.pronounceText(LINE), CUE), CUE, 30));
  for (const f of speechTrack(phones, CUE, 30)) for (const v of Object.values(f.pose)) assert.ok(v >= 0 && v <= 1);
});
