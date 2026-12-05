import { test, expect } from "bun:test";
import { STYLE_CATALOGUE, stylePins, styleIdOf, hairOf, validateHair, CUTS, TIES, BANGS } from "../src/character-hair/index.ts";

test("every catalogue style builds a valid recipe on both bases (no style is gendered)", () => {
  for (const e of STYLE_CATALOGUE) for (const frame of ["f", "m"] as const) for (const seed of [1, 2, 3]) {
    const r = hairOf(seed, { frame }, stylePins(e.id));
    expect(validateHair(r).filter((i) => i.check !== "tie")).toEqual([]);
    for (const [k, v] of Object.entries(e.pins)) expect((r.style as any)[k]).toEqual(v);
  }
});

test("a catalogue style is named back by styleIdOf (tie, cut and variant styles)", () => {
  for (const e of STYLE_CATALOGUE) {
    if (e.family === "bangs") continue;   // (bangs go with any cut: named by the cut)
    const r = hairOf(7, { frame: "f" }, { style: { ...e.pins, ...(e.pins.tie && e.pins.tie !== "none" ? { cut: "long" } : { tie: "none" }) } });
    expect(styleIdOf(r.style)).toBe(e.id);
  }
});

test("entries are unique, described, and every cut / tie / bang kind seeds on both frames", () => {
  expect(new Set(STYLE_CATALOGUE.map((e) => e.id)).size).toBe(STYLE_CATALOGUE.length);
  for (const e of STYLE_CATALOGUE) { expect(e.description.length).toBeGreaterThan(10); expect(e.features.length).toBeGreaterThan(0); expect(e.id.startsWith("hair.style.")).toBe(true); }
  for (const frame of ["f", "m"] as const) {
    const cuts = new Set<string>(), ties = new Set<string>(), bangs = new Set<string>();
    for (let s = 0; s < 4000; s++) { const st = hairOf(s, { frame }).style; cuts.add(st.cut); ties.add(st.tie); bangs.add(st.bangs.kind); }
    expect([...CUTS].filter((c) => !cuts.has(c))).toEqual([]);
    expect([...TIES].filter((t) => !ties.has(t))).toEqual([]);
    expect([...BANGS].filter((b) => !bangs.has(b))).toEqual([]);
  }
});
