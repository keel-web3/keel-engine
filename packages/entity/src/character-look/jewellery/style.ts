// Piercing sites and style clusters (SYSTEM.md 10.1). Who wears what is drawn from a STYLE CLUSTER (none, minimal, traditional,
// alt-punk, maximalist), and the cluster, not a gender rule, sets how many and which sites. Presentation (the frame) only
// tilts the cluster weights, softly, with a real cross-over probability: any figure can draw any cluster. No cluster is
// gated by presentation and nothing here models orientation (the surprises come from clusters drawn independently of it).
// The cluster is exported on the look so a tattoo style can correlate with it (SYSTEM.md 10).
//
// Basis. The population rates are anchored on sourced figures (priors.ts SOURCES: BMJ England 2005, French 2018, EU, Laumann):
// non-earlobe piercing 14.6% of women and 5.1% of men (England), sites by share of all piercings (navel 33, nose 19, ear 13,
// tongue 9, nipple 9, eyebrow 8, lip 4, genital 2), navel mostly women, nipple most popular in men, eyebrows for men and nose
// for women in the French survey. The split into clusters and the per-site probabilities inside a cluster are planning
// numbers (unverified); the test pins that the population marginals they imply stay in the sourced bands.
import { publishedStream } from "../../species.ts";
import { ageBandOf, seedAge, type AgeBand, type Basis, type Sex } from "./priors.ts";

export const CLUSTERS = ["none", "minimal", "traditional", "alt-punk", "maximalist"] as const;
export type Cluster = (typeof CLUSTERS)[number];

export type SiteRegion = "ear" | "face" | "tongue" | "navel" | "nipple";
export interface SiteDef {
  readonly id: string;
  readonly region: SiteRegion;
  readonly label: string;
  /** a pair (L and R) or a single midline site */
  readonly sided: boolean;
  /** live: its anatomy anchor and geometry exist; draft: seeded only when asked (the anchor or geometry is not built yet) */
  readonly status: "live" | "draft";
  readonly needs: string;
}
export const PIERCING_SITES = {
  lobe1: { id: "lobe1", region: "ear", label: "lobe (first)", sided: true, status: "live", needs: "ear lobe flap (built)" },
  lobe2: { id: "lobe2", region: "ear", label: "lobe (second)", sided: true, status: "live", needs: "ear lobe flap (built)" },
  lobe3: { id: "lobe3", region: "ear", label: "lobe (third)", sided: true, status: "live", needs: "ear lobe flap (built)" },
  "lobe-stretched": { id: "lobe-stretched", region: "ear", label: "stretched lobe (plug or tunnel)", sided: true, status: "draft", needs: "plug/tunnel geometry on the lobe" },
  helix: { id: "helix", region: "ear", label: "helix", sided: true, status: "live", needs: "ear rim (built)" },
  "upper-helix": { id: "upper-helix", region: "ear", label: "upper helix", sided: true, status: "live", needs: "ear rim (built)" },
  tragus: { id: "tragus", region: "ear", label: "tragus", sided: true, status: "live", needs: "ear tragus (built)" },
  conch: { id: "conch", region: "ear", label: "conch", sided: true, status: "live", needs: "ear concha (built)" },
  industrial: { id: "industrial", region: "ear", label: "industrial (two helix holes, one bar)", sided: true, status: "draft", needs: "straight barbell through two sites" },
  daith: { id: "daith", region: "ear", label: "daith", sided: true, status: "draft", needs: "ear crus anchor and a clicker ring" },
  nostril: { id: "nostril", region: "face", label: "nostril (stud or ring)", sided: true, status: "draft", needs: "face agent: nostril wall anchor" },
  septum: { id: "septum", region: "face", label: "septum", sided: false, status: "draft", needs: "face agent: septum anchor" },
  eyebrow: { id: "eyebrow", region: "face", label: "eyebrow", sided: true, status: "draft", needs: "face agent: brow ridge anchor" },
  labret: { id: "labret", region: "face", label: "lip / labret", sided: false, status: "draft", needs: "face agent: lower-lip anchor" },
  medusa: { id: "medusa", region: "face", label: "medusa (philtrum)", sided: false, status: "draft", needs: "face agent: philtrum anchor" },
  bridge: { id: "bridge", region: "face", label: "bridge", sided: false, status: "draft", needs: "face agent: nasion anchor" },
  tongue: { id: "tongue", region: "tongue", label: "tongue", sided: false, status: "draft", needs: "visible only with the mouth open: mouth interior anchor" },
  navel: { id: "navel", region: "navel", label: "navel", sided: false, status: "draft", needs: "body navel anchor and an exposing outfit" },
  nipple: { id: "nipple", region: "nipple", label: "nipple", sided: true, status: "draft", needs: "chest anchor; under clothing" },
} as const satisfies Record<string, SiteDef>;
export type PiercingSiteId = keyof typeof PIERCING_SITES;
export const isLive = (s: PiercingSiteId): boolean => PIERCING_SITES[s].status === "live";

export interface SitePick { readonly site: PiercingSiteId; readonly side: "L" | "R" | "C" }

const U = (why: string): Basis => ({ unverified: why });
/** P(cluster | presentation), before cross-over. Planning numbers calibrated so the population marginals land in the sourced bands. */
export const CLUSTER_BY_PRESENTATION: Readonly<Record<Sex, Readonly<Record<Cluster, number>>>> = {
  f: { none: 0.02, minimal: 0.3, traditional: 0.56, "alt-punk": 0.05, maximalist: 0.07 },
  m: { none: 0.86, minimal: 0.05, traditional: 0.05, "alt-punk": 0.025, maximalist: 0.015 },
};
/** What anyone can draw, the cross-over distribution: every cluster has real mass whatever the presentation. */
export const CLUSTER_ANY: Readonly<Record<Cluster, number>> = { none: 0.34, minimal: 0.22, traditional: 0.28, "alt-punk": 0.08, maximalist: 0.08 };
/** Cross-over: the share of draws that ignore presentation and draw from CLUSTER_ANY. */
export const CROSSOVER = 0.15;
export const CLUSTER_BASIS: Basis = U("planning split of styles, calibrated to BMJ England non-lobe prevalence 14.6% women / 5.1% men and the French survey's sex pattern; clusters are a design device, not a surveyed taxonomy");
/** Younger people wear more: scales the non-none, non-traditional clusters (the freed mass goes to none, then renormalised). Unverified. */
export const AGE_STYLE_K: Readonly<Record<AgeBand, number>> = { "18-29": 1.35, "30-44": 1.0, "45-59": 0.6, "60+": 0.3 };

/** The cluster weights for a presentation and age: (1 - crossover) x presentation + crossover x anyone, aged, normalised. */
export function clusterWeights(frame: Sex, age: AgeBand): Readonly<Record<Cluster, number>> {
  const w = {} as Record<Cluster, number>;
  let tot = 0;
  for (const c of CLUSTERS) {
    const base = (1 - CROSSOVER) * CLUSTER_BY_PRESENTATION[frame][c] + CROSSOVER * CLUSTER_ANY[c];
    w[c] = c === "minimal" || c === "alt-punk" || c === "maximalist" ? base * AGE_STYLE_K[age] : base;
    tot += w[c];
  }
  for (const c of CLUSTERS) w[c] /= tot;
  return w;
}

export interface ClusterProfile {
  /** P(0, 1, 2, 3 lobe holes per ear) */
  readonly lobeHoles: readonly [number, number, number, number];
  /** P(site) per person (cartilage and face), cluster-set, not gender-set */
  readonly sites: Readonly<Partial<Record<PiercingSiteId, number>>>;
  /** given an ear site is drawn: P(both ears) */
  readonly bothEars: number;
}
export const CLUSTER_PROFILE: Readonly<Record<Cluster, ClusterProfile>> = {
  none: { lobeHoles: [1, 0, 0, 0], sites: {}, bothEars: 0 },
  minimal: { lobeHoles: [0.1, 0.62, 0.24, 0.04], sites: { helix: 0.07, tragus: 0.01, conch: 0.01, nostril: 0.03 }, bothEars: 0.2 },
  traditional: { lobeHoles: [0.12, 0.58, 0.26, 0.04], sites: { helix: 0.03, nostril: 0.01 }, bothEars: 0.3 },
  "alt-punk": {
    lobeHoles: [0.05, 0.2, 0.4, 0.35],
    sites: { "lobe-stretched": 0.2, helix: 0.5, "upper-helix": 0.2, tragus: 0.2, conch: 0.22, industrial: 0.15, daith: 0.1, nostril: 0.35, septum: 0.22, eyebrow: 0.22, labret: 0.2, medusa: 0.05, bridge: 0.04 },
    bothEars: 0.4,
  },
  maximalist: {
    lobeHoles: [0.02, 0.1, 0.38, 0.5],
    sites: { "lobe-stretched": 0.04, helix: 0.7, "upper-helix": 0.35, tragus: 0.35, conch: 0.4, industrial: 0.1, daith: 0.15, nostril: 0.5, septum: 0.12, eyebrow: 0.1, labret: 0.15, medusa: 0.08, bridge: 0.05 },
    bothEars: 0.5,
  },
};
export const PROFILE_BASIS: Basis = U("no source for per-site rates inside a style; the aggregate is held to the sourced non-lobe prevalence and site shares by test/character-look-jewellery-style.test.ts");

const S = (seed: unknown, f: string) => publishedStream(seed, f);

export interface StyleDraw {
  readonly cluster: Cluster;
  readonly picks: readonly SitePick[];
}
export interface StyleCtx { readonly frame: Sex; readonly age?: number; /** also draw sites whose anchor or geometry is not built (default false) */ readonly includeDraft?: boolean }

export function seedStyle(seed: unknown, ctx: StyleCtx): StyleDraw {
  const age = ageBandOf(ctx.age ?? seedAge(S(seed, "jewellery.age")));
  const w = clusterWeights(ctx.frame, age);
  const ur = S(seed, "jewellery.style.cluster");
  let u = ur.f(), cluster: Cluster = "none";
  for (const c of CLUSTERS) { u -= w[c]; if (u < 0) { cluster = c; break; } }
  const prof = CLUSTER_PROFILE[cluster], picks: SitePick[] = [];
  const keep = (s: PiercingSiteId) => ctx.includeDraft || isLive(s);
  // lobes: holes per ear (a matched pair), a stretched lobe replaces the first hole on its ear
  const lr = S(seed, "jewellery.style.lobes").f();
  let acc = 0, holes = 0;
  for (let k = 0; k < 4; k++) { acc += prof.lobeHoles[k]!; if (lr < acc) { holes = k; break; } }
  for (const side of ["L", "R"] as const) for (let k = 0; k < holes; k++) picks.push({ site: `lobe${k + 1}` as PiercingSiteId, side });
  // every other site: its own stream, so pinning one moves no other
  for (const id of Object.keys(prof.sites) as PiercingSiteId[]) {
    const p = prof.sites[id]!;
    if (!keep(id)) continue;
    const def = PIERCING_SITES[id];
    if (S(seed, `jewellery.style.site.${id}`).f() >= p) continue;
    if (!def.sided) { picks.push({ site: id, side: "C" }); continue; }
    const sr = S(seed, `jewellery.style.side.${id}`);
    const both = def.region === "face" ? sr.f() < 0.12 : sr.f() < prof.bothEars;
    const first: "L" | "R" = sr.f() < 0.5 ? "L" : "R";
    picks.push({ site: id, side: first });
    if (both) picks.push({ site: id, side: first === "L" ? "R" : "L" });
  }
  return { cluster, picks };
}

// ---------------------------------------------------------------- face piercings (specs; the geometry waits on the face anchors)

export type FaceKind = "stud" | "ring" | "barbell" | "curved-barbell" | "labret" | "horseshoe" | "captive";
export interface FacePiercing {
  readonly site: PiercingSiteId;
  readonly side: "L" | "R" | "C";
  readonly kind: FaceKind;
  /** ring or bar length, stud head or ball diameter (m) */
  readonly size: number;
  readonly gauge: number;
  readonly metal: import("./materials.ts").JewelleryMetal;
  readonly stone: import("./materials.ts").StoneName | null;
}
const FACE_KINDS: Readonly<Partial<Record<PiercingSiteId, readonly (readonly [FaceKind, number])[]>>> = {
  nostril: [["stud", 0.7], ["ring", 0.3]], septum: [["horseshoe", 0.5], ["ring", 0.3], ["captive", 0.2]],
  eyebrow: [["curved-barbell", 0.7], ["ring", 0.3]], labret: [["labret", 0.7], ["ring", 0.3]], medusa: [["labret", 1]], bridge: [["barbell", 1]],
};
const FACE_GAUGE: Readonly<Partial<Record<PiercingSiteId, readonly [number, number]>>> = { nostril: [0.0008, 0.001], septum: [0.0012, 0.0016], eyebrow: [0.0012, 0.0016], labret: [0.0012, 0.0016], medusa: [0.0012, 0.0014], bridge: [0.0012, 0.0016] };
/** Face piercings for the face sites a style draw picked. Each draws its own stream. */
export function faceFromPicks(seed: unknown, picks: readonly SitePick[], cluster: Cluster): FacePiercing[] {
  const out: FacePiercing[] = [];
  for (const p of picks) {
    if (PIERCING_SITES[p.site].region !== "face") continue;
    const k = `jewellery.face.${p.site}.${p.side}`, r = S(seed, k), kw = FACE_KINDS[p.site]!;
    let u = r.f() * kw.reduce((a, e) => a + e[1], 0), kind = kw[kw.length - 1]![0];
    for (const [v, x] of kw) { u -= x; if (u < 0) { kind = v; break; } }
    const g = FACE_GAUGE[p.site]!, gauge = +(g[0] + (g[1] - g[0]) * r.f()).toFixed(5);
    const metalW: readonly (readonly [import("./materials.ts").JewelleryMetal, number])[] = cluster === "alt-punk" ? [["steel", 0.45], ["titanium", 0.2], ["gunmetal", 0.2], ["silver", 0.15]] : [["gold", 0.4], ["silver", 0.3], ["titanium", 0.15], ["white-gold", 0.1], ["rose-gold", 0.05]];
    let mu = r.f() * metalW.reduce((a, e) => a + e[1], 0), metal = metalW[0]![0];
    for (const [v, x] of metalW) { mu -= x; if (mu < 0) { metal = v; break; } }
    const ring = kind === "ring" || kind === "horseshoe" || kind === "captive";
    const size = ring ? +(0.008 + 0.004 * r.f()).toFixed(5) : kind === "stud" ? +(0.0015 + 0.0015 * r.f()).toFixed(5) : +(0.008 + 0.006 * r.f()).toFixed(5);
    out.push({ site: p.site, side: p.side, kind, size, gauge, metal, stone: kind === "stud" && r.f() < 0.5 ? "cz-clear" : null });
  }
  return out;
}
