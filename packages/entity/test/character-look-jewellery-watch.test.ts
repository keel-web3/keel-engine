// Watches: seeded by sex and age, fitted to the wrist's section (case on the dorsal surface, strap an offset curve of the
// section with the wrist's perimeter plus an ease), over or under the sleeve, and the diagnose rules.
import { test } from "bun:test";
import assert from "node:assert/strict";
import {
  CASE_SHAPES, STRAP_KINDS, WATCH_KINDS, conformWatch, diagnoseWatch, ellipsePerimeter, failed, fitWatch, fitWatchUnderSleeve, seedWatch, toWorld, watchClockTime, watchParts, wristFromCircumference, wristPerimeter,
  type WatchSpec,
} from "../src/character-look/jewellery/index.ts";

const herWrist = (sleeve?: { thick: number; cuffS: number }) => wristFromCircumference(0.152, { sleeve: sleeve ?? null });
const himWrist = (sleeve?: { thick: number; cuffS: number }) => wristFromCircumference(0.172, { sleeve: sleeve ?? null });
const base: WatchSpec = {
  kind: "analogue", side: "L", shape: "round", metal: "steel", diameter: 0.038, thickness: 0.009, lugWidth: 0.02, bezel: "thin", dial: "baton", dialColour: "black",
  strap: "leather", strapColour: "brown", strapThick: 0.003, ease: 0.4, cuff: "over", offset: 0.008, crown: "plain", date: true,
};

test("wrist: the perimeter of the section is the circumference it was made from", () => {
  const w = herWrist();
  assert.ok(Math.abs(wristPerimeter(w, 0) - 0.152) < 0.0005, `${wristPerimeter(w, 0)}`);
  assert.ok(wristPerimeter(w, 0.05) > wristPerimeter(w, 0));
  assert.ok(Math.abs(ellipsePerimeter(0.03, 0.03) - 2 * Math.PI * 0.03) < 1e-9);
});

test("seeded watches: deterministic, by sex and age, kinds and straps all drawn, sizes in the band", () => {
  const rate = (frame: "f" | "m", age: number) => { let n = 0; for (let i = 0; i < 800; i++) { const w = seedWatch(i, { frame, age }); assert.deepEqual(w, seedWatch(i, { frame, age })); if (w) n++; } return n / 800; };
  const f = rate("f", 25), m = rate("m", 55);
  assert.ok(f > 0.2 && f < 0.5 && m > 0.4 && m < 0.7, `${f} ${m}`);
  const kinds = new Set<string>(), straps = new Set<string>(), shapes = new Set<string>();
  let smartYoung = 0, nYoung = 0, smartOld = 0, nOld = 0;
  for (let i = 0; i < 1500; i++) {
    const w = seedWatch(i, { frame: i & 1 ? "f" : "m", age: 22 }), o = seedWatch(i, { frame: i & 1 ? "f" : "m", age: 72 });
    if (w) { assert.equal(w.cuff,"under"); kinds.add(w.kind); straps.add(w.strap); shapes.add(w.shape); nYoung++; if (w.kind === "smart") smartYoung++; assert.ok(w.diameter >= 0.026 && w.diameter <= 0.048, `${w.diameter}`); assert.ok(w.lugWidth >= 0.012 && w.lugWidth <= 0.024); }
    if (o) { nOld++; if (o.kind === "smart") smartOld++; }
  }
  for (const k of WATCH_KINDS) assert.ok(kinds.has(k), k);
  for (const k of STRAP_KINDS) assert.ok(straps.has(k), k);
  for (const k of CASE_SHAPES) assert.ok(shapes.has(k), k);
  assert.ok(smartYoung / nYoung > smartOld / nOld, "smart is commoner when young");
});

test("fit: every strap and case builds, sits on the wrist, the strap fits its perimeter, either wrist", () => {
  for (const wrist of [herWrist(), himWrist()]) for (const side of ["L", "R"] as const) for (const strap of STRAP_KINDS) for (const shape of CASE_SHAPES) {
    const spec: WatchSpec = { ...base, side, strap, shape, strapThick: strap === "mesh" || strap === "nato" ? 0.0016 : 0.003, diameter: wrist.skin(0).a > 0.03 ? 0.042 : 0.034 };
    const fit = fitWatch(spec, wrist), built = watchParts(spec, fit);
    assert.deepEqual(failed(diagnoseWatch(fit, wrist)), [], `${side} ${strap} ${shape} ${JSON.stringify(failed(diagnoseWatch(fit, wrist)))}`);
    assert.ok(built.parts.length > 5);
    for (const p of built.parts) assert.ok(p.pos.length === p.nor.length && p.ix.every((i) => i < p.pos.length / 3) && p.pos.every(Number.isFinite), `${strap} ${shape} ${p.cls}`);
    assert.ok(fit.worn === "skin");
    assert.ok(Math.abs(fit.frame.x[1]) > 0.9, "the crown's axis runs along the forearm");
    // a standard watch: the crown toward the hand on the left wrist, toward the elbow on the right
    assert.ok(side === "L" ? fit.frame.x[1] < 0 : fit.frame.x[1] > 0);
  }
});

test("seeded watches fit and pass on every body in a sheet", () => {
  let n = 0;
  for (let i = 0; i < 400; i++) for (const [frame, wrist] of [["f", herWrist()], ["m", himWrist()]] as const) {
    const w = seedWatch(i, { frame, age: 40 });
    if (!w) continue;
    const fit = fitWatch(w, wrist);
    assert.deepEqual(failed(diagnoseWatch(fit, wrist)).map((x) => x.rule), [], `${i} ${frame} ${JSON.stringify(w)} ${JSON.stringify(failed(diagnoseWatch(fit, wrist)))}`);
    n++;
  }
  assert.ok(n > 150);
});

test("the clothing stack: bare wrist, a sleeve covering it worn over, or under the cuff and hidden", () => {
  const bare = fitWatch(base, herWrist());
  assert.equal(bare.worn, "skin");
  const sleeve = { thick: 0.0018, cuffS: 0.0 };
  const over = fitWatch({ ...base, cuff: "over" }, herWrist(sleeve));
  assert.equal(over.worn, "over-cuff");
  // worn over the sleeve: the strap rides the sleeve's surface (a larger section), the case higher by the cuff's thickness
  assert.ok(over.frame.o[2] > bare.frame.o[2] + 0.0012, `${over.frame.o[2]} ${bare.frame.o[2]}`);
  assert.ok(over.innerPerimeter > bare.innerPerimeter);
  const under = fitWatch({ ...base, cuff: "under" }, herWrist(sleeve));
  assert.equal(under.worn, "under-cuff");
  assert.ok(under.hidden > 0.9);
  assert.ok(failed(diagnoseWatch(under, herWrist(sleeve))).some((f) => f.rule === "watch.sleeve-hides-case"));
  // a sleeve that ends above the case leaves it bare
  const short = fitWatch(base, herWrist({ thick: 0.002, cuffS: 0.2 }));
  assert.equal(short.worn, "skin");
});

test("the rendered band clears a tapered wrist and an offset cuff lip across its width", () => {
  const skin = (s: number) => ({ a: 0.023 + s * 0.13, b: 0.017 + s * 0.09, cx: s * 0.07, cz: -s * 0.11 });
  const cuffS = 0.031;
  const sleeve = (s: number) => {
    if (s < cuffS) return null;
    const e = skin(s);
    return { a: e.a + 0.0015, b: e.b + 0.0025, cx: e.cx + 0.001, cz: e.cz - 0.001 };
  };
  const wrist = { skin, sleeve, cuffS, cuffThick: 0.0025 };
  for (const side of ["L", "R"] as const) {
    const spec = { ...base, side };
    const fit = fitWatch(spec, wrist);
    assert.equal(fit.worn, "over-cuff");
    assert.ok(fit.strapClear.byLayer.skin >= 0);
    assert.ok((fit.strapClear.byLayer.cuff ?? -1) >= 0);
    const leather = watchParts(spec, fit).parts.find(p => p.cls === "leather")!;
    let min = Infinity;
    for (let i = 0; i < leather.pos.length; i += 3) {
      const [x, s, z] = toWorld(fit.frame, [leather.pos[i]!, leather.pos[i + 1]!, leather.pos[i + 2]!]);
      for (const section of [skin(s), sleeve(s)]) {
        if (!section) continue;
        const radial = Math.hypot((x - section.cx) / section.a, (z - section.cz) / section.b);
        min = Math.min(min, (radial - 1) * Math.min(section.a, section.b));
      }
    }
    assert.ok(min >= -0.0002, `${side}: ${min * 1000} mm`);
  }
});

test("diagnose names the failures: a case too big for the wrist, a strap too loose, a lug too wide", () => {
  const w = herWrist();
  const big = diagnoseWatch(fitWatch({ ...base, diameter: 0.058 }, w), w);
  assert.ok(failed(big).some((f) => f.rule === "watch.diameter-vs-wrist-max"));
  assert.ok(failed(big)[0]!.owner.includes("watch.ts"));
  const wide = diagnoseWatch(fitWatch({ ...base, lugWidth: 0.03 }, w), w);
  assert.ok(failed(wide).some((f) => f.rule === "watch.lug-width-vs-case-max"));
  const tiny = herWrist(), fitT = fitWatch({ ...base, diameter: 0.03, offset: 0 }, tiny);
  const sunk = { ...fitT, minBackGap: -0.001 };
  assert.ok(failed(diagnoseWatch(sunk, tiny)).some((f) => f.rule === "watch.case-not-sunk"));
  const loose = { ...fitT, innerPerimeter: fitT.wristPerimeter * 1.3 };
  assert.ok(failed(diagnoseWatch(loose, tiny)).some((f) => f.rule === "watch.strap-fit-max"));
});

test("conformWatch: every seeded watch on every wrist, bare or under a jacket cuff, passes size and strap fit by construction", () => {
  let n = 0;
  for (const c of [0.1, 0.125, 0.152, 0.172, 0.2]) for (const sleeve of [null, { thick: 0.004, cuffS: 0.02 }, { thick: 0.008, cuffS: 0 }]) {
    const wrist = wristFromCircumference(c, { sleeve });
    for (let i = 0; i < 120; i++) {
      const w0 = seedWatch(i, { frame: i % 2 ? "m" : "f", age: 20 + (i % 50) });
      if (!w0) continue;
      const w = conformWatch(w0, wrist), bad = failed(diagnoseWatch(fitWatch(w, wrist), wrist)).filter((f) => /diameter-vs-wrist|strap-fit|lug-width/.test(f.rule));
      assert.deepEqual(bad.map((f) => `${f.rule} ${f.value}`), [], `c=${c} seed=${i}`);
      n++;
    }
  }
  assert.ok(n > 300);
});

test("wrap recipe measures the selected wrist and enforces the allowed inner size", () => {
  const narrow=herWrist(), wide=himWrist(), wrap={padding:.002,minInner:.024,maxInner:.029};
  const a=fitWatch({...base,strap:"metal-link",wrap},narrow);
  const b=fitWatch({...base,strap:"metal-link",wrap},wide);
  assert.ok(a.innerPerimeter>fitWatch(base,narrow).innerPerimeter);
  assert.ok(b.innerPerimeter>a.innerPerimeter);
  assert.equal(fitWatch({...base,wrap:{...wrap,maxInner:.01}},narrow).fits,false);
  assert.equal(fitWatch({...base,wrap:{padding:.002,minInner:.01,maxInner:.08}},wide).fits,true);
});

test("live watch exposes moving parts and follows local time through midnight", () => {
  const almost=watchClockTime(new Date(2026,11,6,23,59,59));
  const midnight=watchClockTime(new Date(2026,11,7,0,0,0));
  assert.equal(almost.digits,"2359");
  assert.equal(midnight.digits,"0000");
  assert.ok(midnight.angles.every(a=>a===0));
  assert.ok(Math.abs(watchClockTime(new Date(2026,11,7,3,15,30)).angles[2]!+Math.PI)<1e-8);
  for(const kind of ["analogue","digital","smart"] as const){
    const spec={...base,kind};
    const wrist=herWrist();
    const {clock}=watchParts(spec,fitWatch(spec,wrist),{liveClock:true});
    assert.ok(clock);
    if(kind==="analogue")assert.equal(clock.hands.length,3);
    else assert.deepEqual(clock.digits.map(d=>d.length),[7,7,7,7]);
  }
});


test("skin-only wardrobe fit conceals covered watches and leaves exposed wrists visible", () => {
  const legacy = { ...base, cuff: "over" } as const;
  const bare = fitWatchUnderSleeve(legacy, herWrist());
  const shortSleeve = fitWatchUnderSleeve(legacy, herWrist({thick:.003,cuffS:.20}));
  const longSleeve = fitWatchUnderSleeve(legacy, herWrist({thick:.003,cuffS:0}));
  const crossing = fitWatchUnderSleeve(legacy, herWrist({thick:.003,cuffS:bare.fit.caseS[1]-.002}));
  assert.ok(!bare.hidden && !shortSleeve.hidden);
  assert.equal(bare.fit.worn,"skin");
  assert.deepEqual(shortSleeve.fit.frame,bare.fit.frame);
  assert.equal(longSleeve.fit.worn,"under-cuff");
  assert.deepEqual(longSleeve.fit.frame,bare.fit.frame);
  assert.ok(longSleeve.hidden && crossing.hidden);
});
