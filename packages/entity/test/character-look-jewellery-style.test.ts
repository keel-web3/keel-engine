import { test } from "bun:test";
import assert from "node:assert/strict";
import { CLUSTERS, CLUSTER_ANY, CLUSTER_BY_PRESENTATION, CLUSTER_PROFILE, CROSSOVER, PIERCING_SITES, clusterWeights, faceFromPicks, isLive, seedJewellery, seedStyle } from "../src/character-look/jewellery/index.ts";

const N = 8000;
const draw = (frame: "f" | "m", includeDraft: boolean) => Array.from({ length: N }, (_, i) => seedStyle(`s${frame}${i}`, { frame, includeDraft }));
const isLobe = (s: string) => s.startsWith("lobe");

test("style: deterministic, and the cluster is on the look at piercings.cluster (the catalogue's path)", () => {
  assert.deepEqual(seedStyle("abc", { frame: "f" }), seedStyle("abc", { frame: "f" }));
  const j = seedJewellery("abc", { frame: "m" });
  assert.ok(CLUSTERS.includes(j.piercings!.cluster));
});

test("cluster weights: every cluster has real mass for every presentation (cross-over, no gating)", () => {
  for (const frame of ["f", "m"] as const) for (const age of ["18-29", "30-44", "45-59", "60+"] as const) {
    const w = clusterWeights(frame, age);
    assert.ok(Math.abs(CLUSTERS.reduce((s, c) => s + w[c], 0) - 1) < 1e-9);
    for (const c of CLUSTERS) assert.ok(w[c] >= 0.005, `${frame} ${age} ${c} ${w[c]}`);
  }
  // the cross-over is a real share, and the table is a mixture of presentation and anyone
  assert.ok(CROSSOVER >= 0.1);
  for (const c of CLUSTERS) assert.ok(CLUSTER_ANY[c] > 0 && CLUSTER_BY_PRESENTATION.m[c] > 0 && CLUSTER_BY_PRESENTATION.f[c] > 0);
});

test("population marginals stay in the sourced bands (BMJ England non-lobe 14.6% women, 5.1% men; EU ever-pierced 81.5% / 14.9%)", () => {
  const f = draw("f", true), m = draw("m", true);
  const nonLobe = (d: ReturnType<typeof draw>) => d.filter((x) => x.picks.some((p) => !isLobe(p.site))).length / d.length;
  const lobe = (d: ReturnType<typeof draw>) => d.filter((x) => x.picks.some((p) => isLobe(p.site))).length / d.length;
  assert.ok(nonLobe(f) > 0.1 && nonLobe(f) < 0.21, `women non-lobe ${nonLobe(f)}`);
  assert.ok(nonLobe(m) > 0.035 && nonLobe(m) < 0.08, `men non-lobe ${nonLobe(m)}`);
  assert.ok(nonLobe(f) > 1.8 * nonLobe(m), "women clearly more than men (England: about 3x)");
  assert.ok(lobe(f) > 0.72 && lobe(f) < 0.86, `women lobe ${lobe(f)}`);
  assert.ok(lobe(m) > 0.1 && lobe(m) < 0.3, `men lobe ${lobe(m)}`);
});

test("cross-over: men draw alt-punk and maximalist, women draw none and minimal; heavy stackers of either presentation exist", () => {
  const f = draw("f", true), m = draw("m", true);
  const share = (d: ReturnType<typeof draw>, c: string) => d.filter((x) => x.cluster === c).length / d.length;
  assert.ok(share(m, "alt-punk") > 0.01 && share(m, "maximalist") > 0.008, `${share(m, "alt-punk")} ${share(m, "maximalist")}`);
  assert.ok(share(f, "none") > 0.04 && share(f, "minimal") > 0.2);
  assert.ok(m.some((x) => x.picks.length >= 6), "a man with six or more sites");
  assert.ok(f.some((x) => x.picks.length <= 1) && f.some((x) => x.picks.length === 0), "a woman with none");
  // the cluster, not the frame, sets the sites: given the cluster, the site count distribution does not depend on frame
  const mean = (d: ReturnType<typeof draw>, c: string) => { const s = d.filter((x) => x.cluster === c); return s.reduce((a, x) => a + x.picks.length, 0) / Math.max(1, s.length); };
  assert.ok(Math.abs(mean(f, "alt-punk") - mean(m, "alt-punk")) < 1.0, `${mean(f, "alt-punk")} vs ${mean(m, "alt-punk")}`);
  assert.ok(mean(f, "alt-punk") > mean(f, "minimal") + 2);
});

test("every drawn site exists, draft sites only when asked, and the profile only names known sites", () => {
  for (const c of CLUSTERS) for (const id of Object.keys(CLUSTER_PROFILE[c].sites)) assert.ok(id in PIERCING_SITES, id);
  for (const x of draw("f", false).slice(0, 2000).concat(draw("m", false).slice(0, 2000))) for (const p of x.picks) assert.ok(isLive(p.site), `draft ${p.site} drawn without includeDraft`);
  const all = draw("f", true).concat(draw("m", true));
  const seen = new Set(all.flatMap((x) => x.picks.map((p) => p.site)));
  for (const id of ["nostril", "septum", "eyebrow", "labret", "medusa", "bridge", "industrial", "daith", "lobe-stretched", "conch", "tragus", "helix"] as const) assert.ok(seen.has(id), `${id} never drawn`);
  for (const t of ["tongue", "navel", "nipple"] as const) assert.equal(PIERCING_SITES[t].status, "draft");
  for (const x of all.slice(0, 4000)) for (const p of x.picks) assert.equal(PIERCING_SITES[p.site].sided ? p.side !== "C" : p.side === "C", true, p.site);
});

test("a midline site is single, a sided one may be a pair, and ear holes are a matched stack from lobe1", () => {
  for (const x of draw("m", true).slice(0, 3000)) {
    for (const side of ["L", "R"] as const) {
      const n = x.picks.filter((p) => p.side === side && isLobe(p.site) && p.site !== "lobe-stretched").length;
      for (let k = 1; k <= n; k++) assert.ok(x.picks.some((p) => p.side === side && p.site === `lobe${k}`));
    }
  }
});

test("face specs: kinds and gauges fit their site, live looks carry none by default, drawn ones when asked", () => {
  assert.deepEqual(seedJewellery("zz1", { frame: "f" }).piercings!.face, []);
  let any = false;
  for (let i = 0; i < 400; i++) {
    const s = seedStyle(`face${i}`, { frame: i % 2 ? "m" : "f", includeDraft: true });
    for (const f of faceFromPicks(`face${i}`, s.picks, s.cluster)) {
      any = true;
      assert.equal(PIERCING_SITES[f.site].region, "face");
      assert.ok(f.gauge >= 0.0008 && f.gauge <= 0.0016 && f.size > 0.001 && f.size < 0.016);
      if (f.site === "bridge") assert.equal(f.kind, "barbell");
      if (f.site === "medusa") assert.equal(f.kind, "labret");
    }
  }
  assert.ok(any);
});

test("no orientation variable anywhere in the style program", async () => {
  const src = await Bun.file(new URL("../src/character-look/jewellery/style.ts", import.meta.url)).text();
  const code = src.split("\n").filter((l) => !l.trim().startsWith("//")).join("\n");
  assert.ok(!/orientation|gay|lesbian|queer|sexuality/i.test(code));
});
