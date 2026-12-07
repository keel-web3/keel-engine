// Earrings: one generative program (keel.character@1 jewellery.earrings). Studs, hoops, huggies, drops and climbers are
// ranges of a few primitives (a hoop is an inner-diameter range at a gauge; a huggie the small, thick end of it; a drop
// a hang length under a post), with up to three lobe holes and cartilage piercings per ear, drawn from the population
// priors (priors.ts). Where a piece rests or hangs is simulated, never authored: a hoop swings about its hole under
// gravity and stops against the jaw, neck and collar (the outer shell); a drop is a short chain on the lobe, a pendulum.
// Item space: origin at the hole's centre, +z the hole axis out of the ear (the stud's face), +y up. Head space: the
// head's own (+x the character's left, +y up, +z forward).
import { fnv1a32 } from "@keel-engine/core";
import { choiceStream } from "../../species.ts";
import {
  add, append, arc, crs, dirToWorld, dot, empty, flatShade, frameOf, gem, lathe, len, nrm, part, scl, sphere, sub, teardrop, toWorld, tube, extrude, slab,
  type Frame, type GemCut, type Part, type V3, type MeshArrays,
} from "./geom.ts";
import { JEWELLERY_METALS, STONES, GRAMS, type JewelleryMetal, type StoneName } from "./materials.ts";
import { AGE_BANDS, ageBandOf, EAR_KIND_W, LOBE_HOLES, METAL_W, P_CARTILAGE, P_CARTILAGE_BASIS, P_LOBE_PIERCED, P_MATCHED_PAIR, pickW, seedAge, type AgeBand, type Sex } from "./priors.ts";
import type { Cluster, SitePick } from "./style.ts";
import { OWNER, finding, type JewelleryFinding } from "./diagnose.ts";

// ---------------------------------------------------------------- primitives

export const EAR_SITES = ["lobe1", "lobe2", "lobe3", "helix", "upper-helix", "tragus", "conch"] as const;
export type EarSiteName = (typeof EAR_SITES)[number];
export const EARRING_KINDS = ["stud", "hoop", "huggie", "drop", "climber"] as const;
export type EarringKind = (typeof EARRING_KINDS)[number];
export const ORNAMENTS = ["none", "ball", "teardrop", "bar", "disc", "star", "pearl"] as const;
export type Ornament = (typeof ORNAMENTS)[number];
export const SETTINGS = ["prong", "bezel", "flat"] as const;
export type Setting = (typeof SETTINGS)[number];

/** Named variants as ranges of one primitive (metres). A hoop is an inner-diameter range; a stud head a width range. */
export const EAR_RANGES = {
  hoop: { small: [0.014, 0.022], medium: [0.023, 0.035], large: [0.036, 0.05], statement: [0.051, 0.07] },
  huggie: { fine: [0.007, 0.009], regular: [0.009, 0.012], wide: [0.012, 0.016] },
  stud: { pin: [0.0015, 0.0025], small: [0.0025, 0.004], medium: [0.004, 0.006], statement: [0.006, 0.009] },
  drop: { short: [0.014, 0.024], mid: [0.025, 0.045], long: [0.046, 0.075] },
  climber: { short: [0.014, 0.022], long: [0.023, 0.04] },
  /** wire gauge (m): fine 0.8 mm .. thick 2.5 mm */
  gauge: [0.0008, 0.0025],
  /** a piercing's post / wire gauge standard: 20 g .. 14 g (0.8 .. 1.6 mm) for the lobe; the band a seed draws in */
  post: [0.0006, 0.0012],
} as const;
type Range = readonly [number, number];
const pickR = (r: ReturnType<typeof choiceStream>, w: readonly (readonly [Range, number])[]): Range => pickW(r, w);
export function rangeName(kind: "hoop" | "huggie" | "stud" | "drop" | "climber", v: number): string {
  const R = EAR_RANGES[kind] as Record<string, Range>;
  let best = "", bd = Infinity;
  for (const [k, [a, b]] of Object.entries(R)) { const d = v < a ? a - v : v > b ? v - b : 0; if (d < bd) { bd = d; best = k; } }
  return best;
}

export interface StoneSpec { readonly kind: GemCut | "pearl"; readonly colour: StoneName; /** width (m) */ readonly size: number; readonly setting: Setting }
export interface EarringSpec {
  readonly kind: EarringKind;
  readonly metal: JewelleryMetal;
  /** stud head width / hoop and huggie inner diameter / drop and climber length (m): the one size primitive */
  readonly size: number;
  /** wire (hoop, huggie band thickness, post) gauge (m) */
  readonly gauge: number;
  readonly stone: StoneSpec | null;
  /** drops: what hangs at the end of the chain */
  readonly ornament: Ornament;
  /** pave: a row of tiny stones on a huggie / climber */
  readonly pave: boolean;
}
/** Optional recipe controls in metres, relative to the anatomical site. */
export interface EarAnchor {
  readonly padding?: number;
  readonly offset?: readonly [up: number, forward: number];
}
export interface Piercing { readonly site: EarSiteName; readonly item: EarringSpec; readonly anchor?: EarAnchor }
export interface EarJewellery { readonly L: readonly Piercing[]; readonly R: readonly Piercing[] }

const canon = (v: unknown): string => JSON.stringify(v, (_k, x) => (typeof x === "number" ? +x.toFixed(6) : x));
/** The stage key: what the geometry and the sim read (the metal's colour is material only). */
export function earringKey(e: EarJewellery): string {
  const strip = (p: Piercing) => [p.site, p.item.kind, p.item.size, p.item.gauge, p.item.stone?.kind ?? null, p.item.stone?.size ?? null, p.item.stone?.setting ?? null, p.item.ornament, p.item.pave,
    ...(p.anchor ? [[p.anchor.padding ?? null, p.anchor.offset ?? null]] : [])];
  return fnv1a32(canon([e.L.map(strip), e.R.map(strip)])).toString(16).padStart(8, "0");
}
export const earringMaterialKey = (e: EarJewellery): string => fnv1a32(canon([e.L, e.R].map((s) => s.map((p) => [p.item.metal, p.item.stone?.colour])))).toString(16).padStart(8, "0");

/** Mass (grams) from the geometry's volumes: wire, band, head, stone, chain and ornament. */
export function earringMass(s: EarringSpec): number {
  const d = JEWELLERY_METALS[s.metal].density, g = s.gauge, post = Math.PI * (EAR_RANGES.post[0] ** 2) * 0.009;
  const stone = s.stone ? GRAMS((4 / 3) * Math.PI * (s.stone.size / 2) ** 3 * 0.55, STONES[s.stone.colour].density) : 0;
  switch (s.kind) {
    case "stud": return GRAMS(post + (s.stone ? 0 : (4 / 3) * Math.PI * (s.size / 2) ** 3 * 0.8) + 0.00000002, d) + stone;
    case "hoop": return GRAMS(Math.PI * (g / 2) ** 2 * Math.PI * (s.size + g), d) + stone;
    case "huggie": return GRAMS(Math.PI * (g / 2) * (g * 2.2) * Math.PI * (s.size + g) * 0.9, d) + stone + (s.pave ? 0.02 : 0);
    case "drop": return GRAMS(post + Math.PI * (0.00035 ** 2) * s.size + ornamentVolume(s), d) + stone;
    case "climber": return GRAMS(Math.PI * (g / 2) ** 2 * s.size * 1.1 + post, d) + stone + (s.pave ? 0.03 : 0);
  }
}
const ornamentVolume = (s: EarringSpec) => { const r = Math.max(0.0012, s.size * 0.08); return (s.ornament === "none" ? 0 : (4 / 3) * Math.PI * r ** 3 * 0.7); };

// ---------------------------------------------------------------- seeding

export interface EarSeedCtx { readonly frame: Sex; /** years; absent: drawn from the seed's own age stream */ readonly age?: number }
const S = (seed: unknown, f: string) => choiceStream(seed, f);
const between = (r: ReturnType<typeof S>, [a, b]: Range) => +(a + (b - a) * r.f()).toFixed(5);

/** Earring kinds and metals by style cluster (unverified planning weights): the cluster, not the wearer's sex, sets the look. */
export const CLUSTER_EAR_KIND: Readonly<Record<Cluster, readonly (readonly [EarringKind, number])[]>> = {
  none: [["stud", 1]],
  minimal: [["stud", 0.55], ["huggie", 0.25], ["hoop", 0.2]],
  traditional: [["stud", 0.45], ["drop", 0.25], ["hoop", 0.2], ["huggie", 0.1]],
  "alt-punk": [["stud", 0.4], ["hoop", 0.3], ["huggie", 0.2], ["climber", 0.06], ["drop", 0.04]],
  maximalist: [["hoop", 0.28], ["drop", 0.24], ["stud", 0.2], ["huggie", 0.14], ["climber", 0.14]],
};
export const CLUSTER_METAL: Readonly<Record<Cluster, readonly (readonly [JewelleryMetal, number])[]>> = {
  none: [["gold", 1]],
  minimal: [["gold", 0.4], ["silver", 0.34], ["white-gold", 0.14], ["rose-gold", 0.12]],
  traditional: [["gold", 0.5], ["white-gold", 0.2], ["silver", 0.2], ["platinum", 0.1]],
  "alt-punk": [["steel", 0.34], ["silver", 0.28], ["titanium", 0.14], ["gunmetal", 0.18], ["gold", 0.06]],
  maximalist: [["gold", 0.34], ["rose-gold", 0.2], ["silver", 0.24], ["white-gold", 0.1], ["gunmetal", 0.06], ["platinum", 0.06]],
};

function seedItem(seed: unknown, key: string, frame: Sex, age: AgeBand, site: EarSiteName, cluster?: Cluster): EarringSpec {
  const r = S(seed, `jewellery.earrings.${key}`);
  const cart = site !== "lobe1" && site !== "lobe2" && site !== "lobe3";
  const metal = pickW(S(seed, "jewellery.metal"), (cluster ? CLUSTER_METAL[cluster] : METAL_W[frame].value) as readonly (readonly [JewelleryMetal, number])[]);
  const lobe = site === "lobe1" ? "first" : site === "lobe2" || site === "lobe3" ? "stack" : "cart";
  let kind: EarringKind;
  if (cart) kind = r.f() < 0.55 ? "stud" : r.f() < 0.75 ? "huggie" : r.f() < 0.5 ? "hoop" : "stud";
  else if (lobe === "stack") kind = r.f() < 0.75 ? "stud" : r.f() < 0.5 ? "huggie" : "hoop";
  else kind = pickW(r, (cluster ? CLUSTER_EAR_KIND[cluster] : EAR_KIND_W[frame].value) as readonly (readonly [EarringKind, number])[]);
  const gr = S(seed, `jewellery.earrings.${key}.gauge`);
  const gauge = between(gr, kind === "hoop" ? [0.0008, frame === "f" ? 0.0018 : 0.0022] : kind === "huggie" ? [0.001, 0.0016] : [0.0008, 0.0014]);
  const sr = S(seed, `jewellery.earrings.${key}.size`);
  let size: number;
  switch (kind) {
    case "stud": size = between(sr, cart ? EAR_RANGES.stud.small : frame === "f" ? [0.0025, 0.006] : [0.003, 0.0065]); break;
    case "hoop": size = between(sr, cart ? EAR_RANGES.hoop.small : pickR(sr, [[EAR_RANGES.hoop.small, 0.34], [EAR_RANGES.hoop.medium, 0.38], [EAR_RANGES.hoop.large, 0.2], [EAR_RANGES.hoop.statement, frame === "f" ? 0.08 : 0.02]])); break;
    case "huggie": size = between(sr, pickR(sr, [[EAR_RANGES.huggie.fine, 0.3], [EAR_RANGES.huggie.regular, 0.5], [EAR_RANGES.huggie.wide, 0.2]])); break;
    case "drop": size = between(sr, pickR(sr, [[EAR_RANGES.drop.short, 0.38], [EAR_RANGES.drop.mid, 0.4], [EAR_RANGES.drop.long, 0.22]])); break;
    case "climber": size = between(sr, pickR(sr, [[EAR_RANGES.climber.short, 0.55], [EAR_RANGES.climber.long, 0.45]])); break;
  }
  const tr = S(seed, `jewellery.earrings.${key}.stone`);
  const wantStone = kind === "stud" ? tr.f() < 0.68 : kind === "drop" ? tr.f() < 0.8 : kind === "climber" ? tr.f() < 0.85 : kind === "huggie" ? tr.f() < 0.4 : tr.f() < 0.05;
  const colour = pickW(tr, [["diamond", 0.3], ["cz-clear", 0.18], ["pearl", 0.12], ["sapphire", 0.06], ["ruby", 0.05], ["emerald", 0.04], ["amethyst", 0.05], ["topaz", 0.05], ["onyx", 0.06], ["opal", 0.04], ["garnet", 0.03], ["turquoise", 0.02]] as const) as StoneName;
  const cut: GemCut | "pearl" = colour === "pearl" ? "pearl" : pickW(tr, [["round", 0.62], ["princess", 0.12], ["cabochon", colour === "opal" || colour === "turquoise" || colour === "onyx" ? 0.9 : 0.06], ["pear", 0.12], ["emerald", 0.06], ["marquise", 0.04]] as const) as GemCut;
  const stoneSize = kind === "stud" ? Math.max(0.0018, size * (cut === "pearl" ? 1 : 0.92)) : kind === "drop" ? between(tr, [0.002, 0.0055]) : kind === "climber" ? between(tr, [0.0012, 0.0025]) : between(tr, [0.0012, 0.0025]);
  const setting: Setting = size > 0.0035 && cut !== "pearl" && cut !== "cabochon" ? (tr.f() < 0.55 ? "prong" : "bezel") : tr.f() < 0.5 ? "bezel" : "flat";
  const or = S(seed, `jewellery.earrings.${key}.ornament`);
  const ornament: Ornament = kind === "drop" ? pickW(or, [["teardrop", 0.3], ["ball", 0.18], ["bar", 0.16], ["disc", 0.12], ["star", 0.08], ["pearl", 0.16]] as const) as Ornament : "none";
  const pave = (kind === "huggie" || kind === "climber") && tr.f() < 0.5;
  return { kind, metal, size, gauge, stone: wantStone || (kind === "climber" && pave) ? { kind: cut, colour, size: stoneSize, setting } : null, ornament, pave };
}

/** The ear piercings for the ear sites a style draw picked (src/character-look/jewellery/style.ts), items drawn per site. */
export function earFromPicks(seed: unknown, picks: readonly SitePick[], cluster: Cluster, ctx: EarSeedCtx): EarJewellery {
  const age = ageBandOf(ctx.age ?? seedAge(S(seed, "jewellery.age")));
  const matched = S(seed, "jewellery.earrings.pair").f() < P_MATCHED_PAIR.value;
  const frame: Sex = cluster === "alt-punk" ? "m" : "f";   // (only the size ranges still read it: studs a little larger for alt-punk)
  const out: { L: Piercing[]; R: Piercing[] } = { L: [], R: [] };
  for (const p of picks) {
    if (p.side === "C" || !(EAR_SITES as readonly string[]).includes(p.site)) continue;
    const site = p.site as EarSiteName, base = matched ? `${site}` : `${p.side}.${site}`;
    out[p.side].push({ site, item: seedItem(seed, base, frame, age, site, cluster) });
  }
  return out;
}

/** A seeded set of ear piercings and what is worn in them. Each choice draws its own stream: pinning one moves no other. */
export function seedEarJewellery(seed: unknown, ctx: EarSeedCtx): EarJewellery {
  const frame = ctx.frame, age = ageBandOf(ctx.age ?? seedAge(S(seed, "jewellery.age")));
  const none = { L: [], R: [] } as EarJewellery;
  if (S(seed, "jewellery.earrings").f() >= P_LOBE_PIERCED[frame][age].value) return none;
  const hr = S(seed, "jewellery.earrings.holes"), lw = LOBE_HOLES[frame][age].value;
  const u = hr.f(), holes = u < lw[0] ? 1 : u < lw[0] + lw[1] ? 2 : 3;
  const matched = S(seed, "jewellery.earrings.pair").f() < P_MATCHED_PAIR.value;
  const cr = S(seed, "jewellery.earrings.cartilage");
  const sites: EarSiteName[][] = [[], []];
  for (let e = 0; e < 2; e++) for (let k = 0; k < holes; k++) sites[e]!.push(`lobe${k + 1}` as EarSiteName);
  // (cartilage: a helix first, then a tragus or a conch; mostly one ear for a single piercing)
  if (cr.f() < P_CARTILAGE[frame][age]) {
    const n = cr.f() < 0.6 ? 1 : cr.f() < 0.7 ? 2 : 3, both = cr.f() < 0.35;
    const opts: EarSiteName[] = ["helix", "upper-helix", "tragus", "conch"];
    const first = cr.f() < 0.5 ? 0 : 1;
    for (let i = 0; i < n; i++) { const s = opts[i % opts.length]!; sites[first]!.push(s); if (both) sites[1 - first]!.push(s); }
  }
  const items = (side: "L" | "R", list: EarSiteName[]): Piercing[] => list.map((site) => {
    const base = matched ? `${site}` : `${side}.${site}`;
    return { site, item: seedItem(seed, base, frame, age, site) };
  });
  return { L: items("L", sites[0]!), R: items("R", sites[1]!) };
}
export { AGE_BANDS, P_CARTILAGE_BASIS };

// ---------------------------------------------------------------- sites on the ear

/** The wearer's ear (head space, one side): landmarks and the surface queries the site and the sims need. */
export interface EarModel {
  readonly side: "L" | "R";
  readonly lobe: V3; readonly top: V3; readonly tragus: V3;
  /** nearest point on the ear / head surface to p, its outward normal, and the signed distance (+ outside) */
  snap(p: V3): { p: V3; n: V3; d: number };
  /** the tissue's thickness at p (m): the lobe ~4 mm, the helix's rim ~2 mm */
  thickness(p: V3): number;
  /** Exact lobe tissue at a proposed hole, or null when the vertex surface cannot hold it. */
  measureLobe?(guess: V3): { p: V3; n: V3; thick: number } | null;
  /** Intersections with the lobe flap in head space, along the outward X ray. */
  lobeRay?(y: number, z: number): { outer: number; inner: number } | null;
}
export interface Site { readonly name: EarSiteName; readonly side: "L" | "R"; /** hole centre */ readonly p: V3; /** hole axis out of the ear */ readonly n: V3; readonly up: V3; readonly thick: number; readonly frame: Frame }
export interface EarSiteFit extends EarAnchor { readonly gauge?: number }

function siteGuess(m: EarModel, name: EarSiteName): V3 {
  const out = m.side === "L" ? 1 : -1;
  const idx = name === "lobe1" ? 0 : name === "lobe2" ? 1 : name === "lobe3" ? 2 : -1;
  let guess: V3;
  if (idx >= 0) guess = add(m.lobe, [0, 0.0072 + 0.0078 * idx, 0]);
  else if (name === "helix") guess = add(m.top, [out * 0.001, -0.016, -0.004]);
  else if (name === "upper-helix") guess = add(m.top, [out * 0.001, -0.007, 0.0]);
  else if (name === "tragus") guess = m.tragus;
  else guess = lerpV(m.tragus, m.top, 0.5, [out * -0.002, 0, -0.012]);
  return guess;
}

/** Fit a real character's hole without falling back to a nearby patch of cheek. */
export function fitEarSite(m: EarModel, name: EarSiteName, options: EarSiteFit = {}): Site | null {
  if (!name.startsWith("lobe")) return resolveSite(m, name);
  if (!m.lobeRay && !m.measureLobe) return resolveSite(m, name);
  const guess = siteGuess(m, name);
  const hit = m.lobeRay ? measuredLobe(m, name, guess, options) : m.measureLobe!(guess);
  if (!hit) return null;
  const { n, thick } = hit;
  const p = sub(hit.p, scl(n, thick / 2));
  return { name, side: m.side, p, n, up: [0, 1, 0], thick, frame: frameOf(p, n, [0, 1, 0]) };
}

function measuredLobe(m: EarModel, name: EarSiteName, guess: V3, options: EarSiteFit): { p: V3; n: V3; thick: number } | null {
  const bounded = (v: number | undefined, lo: number, hi: number, fallback: number) =>
    v !== undefined && Number.isFinite(v) ? Math.max(lo, Math.min(hi, v)) : fallback;
  const gauge = bounded(options.gauge, ...EAR_RANGES.gauge, EAR_RANGES.gauge[0]);
  const padding = bounded(options.padding, 0, .0012, .00035);
  const edge = gauge * .5 + padding;
  const minimum = Math.max(.0012, gauge + 2 * padding);
  const out = m.side === "L" ? 1 : -1;
  const targetY = guess[1] + (name === "lobe1" ? -.0018 : .0018) + bounded(options.offset?.[0], -.0015, .0015, 0);
  const targetZ = guess[2] + bounded(options.offset?.[1], -.003, .003, 0);
  const measure = (y: number, z: number) => {
    const ray = m.lobeRay!(y, z);
    if (!ray || !Number.isFinite(ray.outer + ray.inner) || ray.outer < out * m.lobe[0] - .009) return null;
    const thick = ray.outer - ray.inner;
    return thick >= minimum && thick <= .014 ? { outer: ray.outer, thick } : null;
  };
  let best: { p: V3; n: V3; thick: number } | null = null;
  let error = Infinity;
  // Where the free bottom of a lobe is narrow, the first hole may sit
  // slightly higher within its own band. Keep the lower point preferred.
  const upperSteps = name === "lobe1" ? 8 : 3;
  for (let j = -3; j <= upperSteps; j++) for (let k = -10; k <= 10; k++) {
    const y = targetY + j * .0005, z = targetZ + k * .0005;
    const ray = measure(y, z);
    if (!ray) continue;
    const cost = (2 * j * j + .5 * k * k) * .00015 - Math.min(ray.thick, .007) * .8;
    // At the lobe-to-head junction a lateral sample can lose the gap
    // behind the flap. Prefer surrounding support without requiring an
    // isolated flap on every side of an otherwise measured channel.
    const supportBonus = .00005;
    if (cost - 4 * supportBonus >= error) continue;
    const supportAt = (r: number) => [measure(y - r, z), measure(y + r, z), measure(y, z - r), measure(y, z + r)].filter(Boolean).length;
    const support = supportAt(edge);
    const score = cost - support * supportBonus;
    // A fold behind the lobe can obscure the second hit on the wider
    // rays. Require a coherent local patch and keep the full depth floor.
    if (score >= error || (support < 2 && supportAt(edge * .35) < 2)) continue;
    error = score;
    best = { p: [out * ray.outer, y, z], n: [out, 0, 0], thick: ray.thick };
  }
  return best;
}

export function resolveSite(m: EarModel, name: EarSiteName): Site {
  const guess = siteGuess(m, name);
  const s = m.snap(guess);
  const thick = Math.max(0.0012, Math.min(0.006, m.thickness(s.p)));
  let n = s.n;
  if (name === "tragus") n = nrm(add(scl(n, 0.2), [0, 0, 0.8]));
  const p = sub(s.p, scl(n, thick / 2));
  return { name, side: m.side, p, n, up: [0, 1, 0], thick, frame: frameOf(p, n, [0, 1, 0]) };
}
const lerpV = (a: V3, b: V3, t: number, o: V3): V3 => [a[0] + (b[0] - a[0]) * t + o[0], a[1] + (b[1] - a[1]) * t + o[1], a[2] + (b[2] - a[2]) * t + o[2]];

// ---------------------------------------------------------------- geometry (item space)

export const setStone = (s: StoneSpec, centre: V3, toward: V3): Part[] => {
  // a stone with its table facing +z of a local frame at `centre`; setting under it
  const f = frameOf(centre, toward, [0, 1, 0]), r = s.size / 2, out: Part[] = [];
  const rgb = STONES[s.colour].rgb;
  if (s.kind === "pearl") { out.push(part("pearl", placeMeshLocal(sphere([0, 0, 0], r, 12), f), rgb)); return out; }
  out.push(part("stone", placeMeshLocal(gem(s.kind, r), f), rgb));
  const m = empty();
  if (s.setting === "bezel") append(m, lathe([[r * 1.12, -r * 0.2], [r * 1.12, r * 0.12], [r * 0.92, r * 0.17], [r * 0.9, r * 0.1]], 18));
  else if (s.setting === "prong") for (let k = 0; k < 4; k++) { const a = (k / 4) * Math.PI * 2 + Math.PI / 4, px = Math.cos(a) * r * 0.98, py = Math.sin(a) * r * 0.98; append(m, tube([[px, py, -r * 0.5], [px, py, r * 0.05], [px * 0.86, py * 0.86, r * 0.2]], Math.max(0.00022, r * 0.1), 5, { caps: true })); }
  else append(m, lathe([[r * 1.0, -r * 0.35], [r * 1.0, 0.0], [0, 0.0]], 16));
  out.push(part("metal", placeMeshLocal(m, f)));
  return out;
};
function placeMeshLocal(m: MeshArrays, f: Frame): MeshArrays {
  const o = empty();
  for (let i = 0; i < m.pos.length; i += 3) { const p = toWorld(f, [m.pos[i]!, m.pos[i + 1]!, m.pos[i + 2]!]), n = dirToWorld(f, [m.nor[i]!, m.nor[i + 1]!, m.nor[i + 2]!]); o.pos.push(...p); o.nor.push(...n); }
  o.ix = m.ix.slice();
  return o;
}

/** The post and its back (a push-back disc), through tissue `thick` thick, head standing `headZ` off the front surface. */
function postParts(thick: number, gauge: number, frontZ: number): Part[] {
  const r = Math.max(0.00032, gauge / 2), m = empty();
  append(m, tube([[0, 0, -thick / 2 - 0.0026], [0, 0, frontZ]], r, 8, { caps: true }));
  const back = lathe([[0, 0], [0.0026, 0], [0.0029, 0.0003], [0.0026, 0.0007], [0.0012, 0.0009], [0, 0.0009]], 14);
  append(m, placeMeshLocal(back, { o: [0, 0, -thick / 2 - 0.0008], x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] }));
  return [part("metal", m)];
}

/** The hoop's centre line in item space (ring in the y-z plane, its top wire along z through the hole). Rc: centre-line radius. */
export function hoopPath(Rc: number, gap = 0.04, n = 56): V3[] {
  // the opening is where a real hinged or clicker hoop opens: at the piercing (the top, theta 0), hidden in the lobe's channel,
  // so the ring below the lobe is unbroken. The wire runs from just past the top round the bottom to just short of it again.
  const out: V3[] = [];
  for (let i = 0; i <= n; i++) { const th = gap + (i / n) * (Math.PI * 2 - 2 * gap); out.push([0, -Rc + Rc * Math.cos(th), Rc * Math.sin(th)]); }
  return out;
}

export interface EarParts {
  readonly parts: readonly Part[];
  /** Fine links whose authored radius can be passed to a wire-coverage renderer. */
  readonly wireParts?: readonly { part: Part; radius: number }[];
  /** Item-space centre of mass (m). */
  readonly com: V3;
  readonly mass: number;
}

/** An earring's parts in item space. drop: nodes (item space, anchor first) from the sim, else a straight hang. */
export function earringParts(spec: EarringSpec, thick: number, o: { nodes?: readonly V3[]; tissueFrame?: Frame; climber?: readonly V3[] } = {}): EarParts {
  const parts: Part[] = [];
  const g = spec.gauge, mass = earringMass(spec);
  let wireParts: { part: Part; radius: number }[] | undefined;
  let com: V3 = [0, 0, 0];
  const front = thick / 2;
  switch (spec.kind) {
    case "stud": {
      const r = spec.size / 2, base = front + 0.0001;
      if (spec.stone) {
        const sr = spec.stone.size / 2, cz = base + (spec.stone.kind === "pearl" ? sr * 0.95 : sr * 0.5);
        parts.push(...postParts(thick, g, base + sr * 0.3));
        parts.push(...setStone(spec.stone, [0, 0, cz], [0, 0, 1]));
      } else {
        parts.push(...postParts(thick, g, base + r * 0.5));
        const m = empty();
        append(m, lathe([[0, base], [r, base], [r * 1.0, base + r * 0.25], [r * 0.82, base + r * 0.8], [r * 0.4, base + r * 1.08], [0, base + r * 1.12]], 24));   // a domed ball stud
        parts.push(part("metal", m));
      }
      com = [0, 0, base];
      break;
    }
    case "hoop": case "huggie": {
      const huggie = spec.kind === "huggie", Rc = spec.size / 2 + g / 2;
      const m = empty();
      const w = huggie ? Math.max(0.0022, g * 2.1) : g;   // (a huggie's band is wider along the hole than it is thick)
      if (huggie) {
        // a thick band: a ring in the y-z plane whose section is wider along the hole (x) than it is thick (radially)
        const rr = g * 0.62, ww = w / 2, R2 = empty(), segs = 64, sec = 12;
        for (let i = 0; i < segs; i++) for (let j = 0; j < sec; j++) {
          const th = (i / segs) * Math.PI * 2 - Math.PI, a = (j / sec) * Math.PI * 2, rad = Rc + Math.cos(a) * rr;
          R2.pos.push(Math.sin(a) * ww, -Rc + rad * Math.cos(th), rad * Math.sin(th));
          const nx = Math.sin(a) / ww, nr = Math.cos(a) / rr, l = Math.hypot(nx, nr);
          R2.nor.push(nx / l, (nr / l) * Math.cos(th), (nr / l) * Math.sin(th));
        }
        for (let i = 0; i < segs; i++) for (let j = 0; j < sec; j++) { const a = i * sec + j, b = i * sec + ((j + 1) % sec), c = ((i + 1) % segs) * sec + j, d = ((i + 1) % segs) * sec + ((j + 1) % sec); R2.ix.push(a, c, b, b, c, d); }
        const rr_ = rr;
        // the ring's top passes the hole along z: shift the band so its section's centre at the top is the hole
        parts.push(part("metal", R2));
        if (spec.pave) {
          const n = Math.max(5, Math.round((Math.PI * 1.15 * Rc) / 0.0016));
          for (let k = 0; k < n; k++) {
            const th = Math.PI * 0.2 + (k / (n - 1)) * Math.PI * 1.6 - Math.PI, rad = Rc + rr * 0.98;
            const p: V3 = [0, -Rc + rad * Math.cos(th), rad * Math.sin(th)];
            parts.push(...setStone({ kind: "round", colour: spec.stone?.colour ?? "diamond", size: 0.0011, setting: "flat" }, p, [0, Math.cos(th), Math.sin(th)]));
          }
        }
      } else {
        append(m, tube(hoopPath(Rc, 0.035, 64), g / 2, g > 0.0014 ? 10 : 8, { caps: true, up: [1, 0, 0] }));
        parts.push(part("metal", m));
        if (spec.stone) {
          // one bead / stone slid on the wire at the bottom
          parts.push(...setStone({ ...spec.stone, size: Math.min(spec.stone.size, Math.max(0.002, g * 2.4)) }, [0, -2 * Rc + 0.0, 0], [1, 0, 0]));
        }
      }
      com = [0, -Rc, 0];
      break;
    }
    case "drop": {
      // post + a small head (ball or stone), a link, a fine chain, the ornament
      const r = Math.max(0.0012, spec.size * 0.05), base = front + 0.0001;
      parts.push(...postParts(thick, g, base + r));
      const head = empty();
      append(head, lathe([[0, base], [r, base], [r * 0.95, base + r * 0.6], [r * 0.5, base + r * 1.7], [0, base + r * 1.8]], 16));
      parts.push(part("metal", head));
      const nodes = o.nodes ?? defaultNodes(spec, 0);
      const chain = empty();
      append(chain, tube(nodes, DROP_WIRE_RADIUS, 5, { caps: true }));
      append(chain, torusRing(nodes[0]!, 0.0016, 0.00026));
      const chainPart = part("metal", outwardDropTube(chain));
      parts.push(chainPart);
      wireParts = [{ part: chainPart, radius: DROP_WIRE_RADIUS }];
      const end = nodes[nodes.length - 1]!, up = nrm(sub(nodes[nodes.length - 2] ?? [0, 1, 0], end));
      const ornament = ornamentParts(spec, end, up, o.tissueFrame);
      if (spec.ornament === "bar") {
        parts.push(...ornament, ...barDropBails(spec, thick, nodes, ornament[0]!));
      } else {
        const pin = spec.ornament !== "none" ? ornament.pop() : undefined;
        parts.push(...ornament);
        if (pin) {
          const pinPart = { ...pin, ...outwardDropTube(pin) };
          parts.push(pinPart);
          wireParts.push({ part: pinPart, radius: DROP_WIRE_RADIUS });
        }
      }
      com = end;
      break;
    }
    case "climber": {
      const base = front + 0.0001, path = o.climber ?? defaultClimber(spec);
      parts.push(...postParts(thick, g, base + 0.0006));
      const m = empty();
      append(m, tube(path, Math.max(0.00034, g * 0.4), 6, { caps: true }));
      parts.push(part("metal", m));
      const n = Math.max(3, Math.round(spec.size / 0.0042));
      for (let k = 0; k < n; k++) {
        const t = (k + 0.5) / n, i = Math.min(path.length - 1, Math.round(t * (path.length - 1))), p = path[i]!;
        const sz = (spec.stone?.size ?? 0.002) * (1 - 0.45 * t);
        parts.push(...setStone({ kind: spec.stone && spec.stone.kind !== "cabochon" ? spec.stone.kind : "round", colour: spec.stone?.colour ?? "diamond", size: sz, setting: "flat" }, add(p, [0, 0, sz * 0.4]), [0, 0, 1]));
      }
      com = path[Math.floor(path.length / 2)]!;
      break;
    }
  }
  return { parts, ...(wireParts ? { wireParts } : {}), com, mass };
}
const DROP_WIRE_RADIUS = .00026;
function torusRing(c: V3, R: number, r: number): MeshArrays { return tube(arc(c, [1, 0, 0], [0, 0, 1], R * 0.5, 0, Math.PI * 2, 14), r, 5, { closed: true }); }

/** Keep the wire's supplied surface normals on its visible front faces. */
function outwardDropTube(m: MeshArrays): MeshArrays {
  const ix = m.ix.slice();
  const xyz = (array: number[], i: number): V3 => [array[3 * i]!, array[3 * i + 1]!, array[3 * i + 2]!];
  for (let i = 0; i < ix.length; i += 3) {
    const a = ix[i]!, b = ix[i + 1]!, c = ix[i + 2]!, origin = xyz(m.pos, a);
    const face = crs(sub(xyz(m.pos, b), origin), sub(xyz(m.pos, c), origin));
    const normal = add(xyz(m.nor, a), add(xyz(m.nor, b), xyz(m.nor, c)));
    if (dot(face, normal) < 0) { ix[i + 1] = c; ix[i + 2] = b; }
  }
  return { ...m, ix };
}

/** Seat both metal bails into the solid ends of the existing fitted chain. */
function barDropBails(spec: EarringSpec, thick: number, nodes: readonly V3[], bar: Part): Part[] {
  const end = nodes[nodes.length - 1]!, prev = nodes[nodes.length - 2]!;
  const lastLink = sub(prev, end), up = nrm(lastLink);
  let barTop = -Infinity;
  for (let i = 0; i < bar.pos.length; i += 3) {
    const p: V3 = [bar.pos[i]!, bar.pos[i + 1]!, bar.pos[i + 2]!];
    barTop = Math.max(barTop, dot(sub(p, end), up));
  }
  const barRadius = Math.max(.0015, Math.min(.0045, spec.size * .10));
  const radius = Math.min(.00060, barRadius * .14);
  const over = Math.min(.0052, len(lastLink) * .64);
  const inset = Math.min(.0015, barRadius * .30);
  const lower = tube([
    add(end, scl(up, over)), add(end, scl(up, over * .82)),
    end, add(end, scl(up, barTop - inset)),
  ], i => i === 0 ? Math.min(DROP_WIRE_RADIUS, radius) : radius, 10, { caps: true });
  const anchor = nodes[0]!, first = sub(nodes[1]!, anchor);
  const studR = Math.max(.0012, spec.size * .05);
  const studSeat: V3 = [0, -Math.min(.00115, studR * .52), thick * .5 + .0001 + studR * .48];
  const upper = tube([studSeat, anchor, add(anchor, scl(nrm(first), Math.min(.0015, len(first) * .3)))],
    Math.min(.00050, radius * .87), 8, { caps: true });
  return [part("metal", outwardDropTube(upper)), part("metal", outwardDropTube(lower))];
}

/** Item-space nodes of a straight hang (anchor under the head, ornament at the end). */
export function defaultNodes(spec: EarringSpec, lean: number): V3[] {
  const n = 6, L = spec.size, out: V3[] = [];
  for (let i = 0; i < n; i++) out.push([Math.sin(lean) * (L * i) / (n - 1), -0.0014 - (L * i) / (n - 1), 0.0012]);
  return out;
}
/** Item-space climber centre line: up from the hole, bowed back toward the ear's rim, lying on a plane just in front of the lobe. */
export function defaultClimber(spec: EarringSpec): V3[] {
  const n = 12, out: V3[] = [];
  for (let i = 0; i < n; i++) { const t = i / (n - 1); out.push([0.0, 0.0006 + spec.size * t, 0.0006 + 0.0012 * Math.sin(t * Math.PI) - 0.0015 * t * t]); }
  return out;
}

/** The drop's ornament, its top at `end` (hanging along -up). */
function ornamentParts(spec: EarringSpec, end: V3, up: V3, _f?: Frame): Part[] {
  const R = Math.max(0.0015, Math.min(0.0045, spec.size * 0.1)), out: Part[] = [];
  const f = frameOf(end, [0, 0, 1], up);
  // frame: y toward the chain (up), z the item's face
  const local = (m: MeshArrays) => placeMeshLocal(m, { o: end, x: f.x, y: up, z: crs(f.x, up) });
  const rgb = spec.stone ? STONES[spec.stone.colour].rgb : undefined;
  switch (spec.ornament) {
    case "ball": { out.push(part("metal", local(sphere([0, -R, 0], R * 0.85, 10)))); break; }
    case "pearl": out.push(part("pearl", local(sphere([0, -R * 1.1, 0], R, 12)), STONES[spec.stone?.colour === "black-pearl" ? "black-pearl" : "pearl"].rgb)); break;
    case "teardrop": {
      const stone = spec.stone && spec.stone.kind !== "pearl";
      if (stone) { out.push(part("stone", local(placeMeshLocal(gem("pear", R * 0.9), { o: [0, -R * 1.5, 0], x: [1, 0, 0], y: [0, 0, 1], z: [0, 0, 1] })), rgb)); const m = empty(); append(m, lathe([[R * 1.0, -0.0002], [R * 1.0, 0.0006], [R * 0.3, 0.0012]], 16)); out.push(part("metal", local(placeMeshLocal(m, { o: [0, -R * 0.35, 0], x: [1, 0, 0], y: [0, 0, 1], z: [0, 1, 0] })))); }
      else out.push(part("metal", local(teardrop([0, -R * 1.5, 0], R * 0.8, R * 1.6))));
      break;
    }
    case "bar": { out.push(part("metal", local(placeMeshLocal(slab(R * 0.42, R * 3.1, R * 0.34, R * 0.15), { o: [0, -R * 1.7, 0], x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] })))); break; }
    case "disc": { out.push(part("metal", local(placeMeshLocal(lathe([[0, -R * 0.14], [R * 1.1, -R * 0.14], [R * 1.15, 0], [R * 1.1, R * 0.14], [0, R * 0.14]], 28), { o: [0, -R * 1.3, 0], x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] })))); break; }
    case "star": {
      const poly: [number, number][] = [];
      for (let i = 0; i < 10; i++) { const a = (i / 10) * Math.PI * 2 + Math.PI / 2, rr = i % 2 ? R * 0.52 : R * 1.2; poly.push([Math.cos(a) * rr, Math.sin(a) * rr]); }
      out.push(part("metal", local(placeMeshLocal(extrude(poly, R * 0.26), { o: [0, -R * 1.45, 0], x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] }))));
      break;
    }
    case "none": break;
  }
  if (spec.ornament !== "none" && spec.ornament !== "bar") {
    // The terminal pin overlaps both the chain end and the pendant's head.
    out.push(part("metal", local(tube([[0, .0002, 0], [0, -R * .28, 0]], .00026, 6, { caps:true }))));
  }
  return out;
}

// ---------------------------------------------------------------- the sims

/** What an earring can hit, in head space: the head, jaw and ear (skin) and everything outside it (collar, shoulder). */
export interface EarShell {
  /** signed distance to the wearer's skin (head, ear, jaw, neck): + outside */
  skin(p: V3): number;
  /** signed distance to the outermost surface (skin or garment, whichever is outermost): + outside */
  outer(p: V3): number;
}

export interface HoopState { phi: number; tilt: readonly [number, number]; valid: boolean; margin: number }
const rotZ = (p: V3, a: number): V3 => [p[0] * Math.cos(a) - p[1] * Math.sin(a), p[0] * Math.sin(a) + p[1] * Math.cos(a), p[2]];
const rotX = (p: V3, a: number): V3 => [p[0], p[1] * Math.cos(a) - p[2] * Math.sin(a), p[1] * Math.sin(a) + p[2] * Math.cos(a)];
const rotY = (p: V3, a: number): V3 => [p[0] * Math.cos(a) + p[2] * Math.sin(a), p[1], -p[0] * Math.sin(a) + p[2] * Math.cos(a)];
/** Item-space position of a ring point at angle th from the top, swung phi about the hole axis and tilted in the channel. */
export function hoopPoint(Rc: number, th: number, phi: number, tilt: readonly [number, number]): V3 {
  const p: V3 = [0, -Rc + Rc * Math.cos(th), Rc * Math.sin(th)];
  return rotY(rotX(rotZ(p, phi), tilt[0]), tilt[1]);
}
const TILT_MAX = 0.26;

/**
 * The hoop's rest: over (swing about the hole, small tilts in the channel) the lowest centre of mass whose wire stays
 * outside the shell (skin, and the outer layers beyond it). Deterministic grid search with a local refinement.
 * gravity: unit vector in head space (down).
 */
/** Where along the ring (rad from the hole) the wire has left the tissue: the half thickness of the lobe plus the wire and a margin. */
export const channelAngle = (spec: EarringSpec, thick: number, yaw = 0): number => Math.min(1.2, exemptRadius(spec, thick, yaw) / (spec.size / 2 + spec.gauge / 2));
/** How far along the wire from the hole it is still inside the lobe: the channel's half thickness, and, with the ring turned about the
 *  vertical (its plane along the side of the head), the wire runs along the flap's own plane for about 9 mm before it leaves the lobe. */
export const exemptRadius = (spec: EarringSpec, thick: number, yaw = 0): number => { const c = thick / 2 + spec.gauge + 0.0008; return c + Math.max(0, 0.009 - c) * Math.abs(Math.sin(yaw)); };
/** The ring's turn about the vertical through the piercing: wide, because the wire turns freely in the lobe. */
export const YAW_MAX = 1.45;

/** The turn about the vertical through the piercing (item y) that puts the ring's plane along the side of the head: its normal the head's
 *  lateral axis (head space x, this ear's side). A real hoop hangs with its plane parallel to the side of the jaw and neck. */
export function planeYaw(f: Frame): number {
  const sg = f.z[0] >= 0 ? 1 : -1, a = sg * f.x[0], c = sg * f.z[0];   // the lateral axis in item x and z; the plane normal after a turn y is (cos y, 0, -sin y)
  let y = Math.atan2(-c, a);
  if (y > Math.PI / 2) y -= Math.PI; if (y <= -Math.PI / 2) y += Math.PI;
  return Math.max(-YAW_MAX, Math.min(YAW_MAX, y));
}

export function solveHoop(spec: EarringSpec, f: Frame, shell: EarShell, gravity: V3 = [0, -1, 0], thick = 0.004, o: { gap?: number; near?: HoopState } = {}): HoopState {
  const Rc = spec.size / 2 + spec.gauge / 2, r = spec.gauge / 2;
  const gl: V3 = [dot(gravity, f.x), dot(gravity, f.y), dot(gravity, f.z)];   // gravity in item space
  const nth = Math.max(24, Math.min(120, Math.ceil((Math.PI * 2 * Rc) / 0.0015)));   // (a sample every 1.5 mm of wire)
  const thsMemo = new Map<number, number[]>();
  const thsFor = (yaw: number): number[] => { const key = Math.round(yaw * 200); let a = thsMemo.get(key); if (!a) { const th0 = channelAngle(spec, thick, yaw); a = Array.from({ length: nth }, (_, i) => th0 + (i / (nth - 1)) * (Math.PI * 2 - 2 * th0)); thsMemo.set(key, a); } return a; };   // along the ring away from the lobe
  // (the contract: `outer` is never above `skin`, the outer shell being the skin inflated by the clothing, so the one
  // outer query bounds both; it is also the cost, because each query samples the head, neck and trunk fields)
  const clear = (phi: number, tilt: readonly [number, number], stopBelow = -Infinity): number => {
    let m = Infinity;
    for (const th of thsFor(tilt[1])) {
      const q = toWorld(f, hoopPoint(Rc, th, phi, tilt));
      m = Math.min(m, shell.outer(q) - r);
      if (m < stopBelow) return m;
    }
    return m;
  };
  const energy = (phi: number, tilt: readonly [number, number]) => { const c = hoopPoint(Rc, Math.PI, phi, tilt); return -(c[0] * gl[0] + c[1] * gl[1] + c[2] * gl[2]); };
  let best: HoopState | null = null, bestE = Infinity;
  const tol = o.gap ?? -0.0002;   // (gap: the clearance the piece rests at against what pushes it)
  const tryAt = (phi: number, t0: number, t1: number) => {
    const tilt: [number, number] = [t0, t1], m = clear(phi, tilt, tol);
    if (m < tol) return;
    const e = energy(phi, tilt) + 0.0006 * (Math.abs(t0) + Math.abs(t1));   // (a hoop sits straight in its channel unless pushed)
    if (e < bestE - 1e-9) { bestE = e; best = { phi, tilt, valid: true, margin: m }; }
  };
  if (o.near) {
    // warm start: the neighbourhood of the pose it is in (a hoop pushed by a collar lies against it, it does not jump)
    const n0 = o.near;
    for (let k = -10; k <= 10; k++) for (const d0 of [0, -0.065, 0.065]) for (const d1 of [0, -0.065, 0.065]) {
      const a = n0.phi + k * 0.05, t0 = Math.max(-TILT_MAX, Math.min(TILT_MAX, n0.tilt[0] + d0)), t1 = Math.max(-YAW_MAX, Math.min(YAW_MAX, n0.tilt[1] + d1));
      if (a >= -1.45 && a <= 1.45) tryAt(a, t0, t1);
    }
    if (!best) return { phi: n0.phi, tilt: n0.tilt, valid: false, margin: -Infinity };
  }
  // the ring's plane: it lies along the surface it hangs against (the side of the jaw and neck), the wire turning freely in the
  // piercing. The turn about the vertical that puts the plane parallel to the skin below the lobe is tried first, then its
  // neighbours, then straight; the swing is the lowest clear one at the turn, so the lower arc rests against the skin.
  if (!best) {
    const yawStar = planeYaw(f);
    const cands = [yawStar]; for (let k = 1; k <= 14; k++) { for (const sg of [-1, 1]) { const y = yawStar + sg * k * 0.1; if (Math.abs(y) <= YAW_MAX) cands.push(y); } }
    cands.push(0);
    for (const y of cands) { for (let a = -1.45; a <= 1.451; a += 0.05) tryAt(a, 0, y); if (best) break; }
  }
  if (!best) for (let a = -1.45; a <= 1.451; a += 0.05) for (const t0 of [0, -0.13, 0.13, -TILT_MAX, TILT_MAX]) for (const t1 of [0, -0.13, 0.13, -TILT_MAX, TILT_MAX]) if (t0 !== 0 || t1 !== 0) tryAt(a, t0, t1);
  if (!best) {
    // nothing clear: take the least-penetrating pose and report it invalid (diagnose reports it)
    let wm = -Infinity, wp = 0;
    for (let a = -1.45; a <= 1.451; a += 0.05) { const m = clear(a, [0, 0]); if (m > wm) { wm = m; wp = a; } }
    return { phi: wp, tilt: [0, 0], valid: false, margin: wm };
  }
  const b: HoopState = best;
  // refine the swing
  let phi = b.phi;
  for (let s = 0.025; s > 0.0015; s *= 0.5) for (const d of [-s, s]) { const m = clear(phi + d, b.tilt); if (m >= tol && energy(phi + d, b.tilt) < energy(phi, b.tilt) - 1e-12) phi += d; }
  return { phi, tilt: b.tilt, valid: true, margin: clear(phi, b.tilt) };
}

/** The runtime hoop: swings about its hole under gravity and the head's acceleration, held out of the shell. */
export class HoopSim {
  phi: number; vel = 0;
  lo = -1.5; hi = 1.5;
  /** gravity (unit, head space) as last felt: where a hoop pushed off its hang pose goes */
  gravity: V3 = [0, -1, 0];
  private stuck = false;
  private readonly rest0: HoopState;
  constructor(readonly spec: EarringSpec, readonly frame: Frame, public rest: HoopState, private shell: EarShell, private thick = 0.004) { this.rest0 = rest; this.phi = rest.phi; this.limits(); }
  /** A cut or a seek: the hoop's rest swing solved again for the gravity and shell as they stand now (a pure function of both, never of the motion or the pose it was built under), at rest, so the frame after a cut is the same whatever came before it. */
  reset(shell: EarShell, gravity: V3 = this.gravity): void {
    const h = solveHoop(this.spec, this.frame, shell, gravity, this.thick);
    this.rest = h.valid ? h : this.rest0; this.phi = this.rest.phi; this.vel = 0; this.gravity = gravity; this.setShell(shell);
  }
  private get Rc() { return this.spec.size / 2 + this.spec.gauge / 2; }
  /** The valid swing interval at the current shell: the contiguous clear range around the rest. */
  /** The wire's clearance of the outer shell at a swing (m), the piece inside its channel excepted. */
  private marginAt(phi: number, step = 0.002): number {
    const Rc = this.Rc, r = this.spec.gauge / 2, f = this.frame, tilt = this.rest.tilt, th0 = channelAngle(this.spec, this.thick, tilt[1]);
    const n = Math.max(14, Math.min(80, Math.ceil((Math.PI * 2 * Rc) / step)));   // (a sample every 2 mm of wire: a big hoop is not missed between samples)
    let m = Infinity;
    for (let k = 0; k < n; k++) { const th = th0 + (k / (n - 1)) * (Math.PI * 2 - 2 * th0); const q = toWorld(f, hoopPoint(Rc, th, phi, tilt)); m = Math.min(m, this.shell.outer(q) - r); }
    return m;
  }
  /** Is the current swing clear of the shell as it is now (a coarse 6 mm check: the shell can move between limit solves)? */
  stillClear(): boolean { return this.stuck || this.marginAt(this.phi, 0.006) >= -0.0004; }
  limits(): void {
    const margin = (phi: number): number => this.marginAt(phi);
    const ok = (phi: number) => margin(phi) >= -0.0002;
    // the shell may have moved onto the rest pose (the head turned and the collar rose): start from the nearest clear swing,
    // or, with none clear, the least-penetrating one (a long hoop over a stand collar rests on it)
    let c = this.rest.phi;
    if (!ok(c)) {
      // the shell moved onto the pose (the head turned and the collar rose): the hoop is pushed off it. It comes to rest against
      // the collider at the lowest pose that clears it, 0.5 mm off (swing about the hole and the channel's tilts), starting from
      // where it is; failing that at any clear pose, failing that the least-penetrating swing
      const solve = (o: { gap?: number; near?: HoopState }) => solveHoop(this.spec, this.frame, this.shell, this.gravity, this.thick, o);
      let h = solve({ near: this.rest, gap: 0.0005 });
      if (!h.valid) h = solve({ near: this.rest });
      if (!h.valid) h = solve({});
      if (h.valid) { this.rest = h; this.phi = h.phi; this.vel = 0; c = h.phi; }
      else {
        let bm = -Infinity, bp = c;
        for (let a = -1.5; a <= 1.501; a += 0.03) { const m = margin(a); if (m > bm) { bm = m; bp = a; } }
        this.lo = this.hi = this.phi = bp; this.stuck = true;
        return;
      }
    }
    let lo = c, hi = c;
    while (lo > -1.5 && ok(lo - 0.03)) lo -= 0.03;
    while (hi < 1.5 && ok(hi + 0.03)) hi += 0.03;
    this.lo = lo; this.hi = hi;
    this.phi = Math.min(this.hi, Math.max(this.lo, this.phi));
    if (!ok(this.phi)) this.phi = c;
  }
  setShell(s: EarShell): void { this.shell = s; this.stuck = false; this.limits(); }
  /** Per-frame upkeep for a live shell that moves a little between frames (breathing, a head turn, a collar). It gives the
   *  same clear swing interval as limits(), but tracks it instead of re-sweeping it. Each bound is re-validated where it
   *  stands and moved by at most `maxSteps` 0.03 rad steps, and a swing the shell has moved onto is pushed to the nearest
   *  clear swing. That costs a handful of margin evaluations per frame. limits() swept up to 100 of them, re-solved the rest
   *  pose (solveHoop) every time the shell crossed the hoop, and did it every frame the hoop rested against a moving
   *  collar: 250 ms frames. The full solve stays for cuts (reset) and for when no clear swing is near. */
  track(s: EarShell, maxSteps = 3): void {
    this.shell = s;
    const ok = (phi: number) => this.marginAt(phi) >= -0.0002;
    if (this.stuck) { this.stuck = false; this.limits(); return; }
    if (!ok(this.phi)) {
      let found: number | null = null;
      for (let k = 1; k <= 12 && found === null; k++) for (const sg of [-1, 1]) { const a = this.phi + sg * k * 0.03; if (a >= -1.5 && a <= 1.5 && ok(a)) { found = a; break; } }
      if (found === null) { this.limits(); return; }
      this.phi = this.lo = this.hi = found; this.vel = 0;
    }
    let lo = Math.min(this.lo, this.phi), hi = Math.max(this.hi, this.phi);
    // contract a bound the shell moved onto, then let a freed bound grow back toward its full sweep
    for (let i = 0; i < maxSteps && lo < this.phi && !ok(lo); i++) lo = Math.min(this.phi, lo + 0.03);
    if (ok(lo)) for (let i = 0; i < maxSteps && lo > -1.5 && ok(lo - 0.03); i++) lo -= 0.03;
    for (let i = 0; i < maxSteps && hi > this.phi && !ok(hi); i++) hi = Math.max(this.phi, hi - 0.03);
    if (ok(hi)) for (let i = 0; i < maxSteps && hi < 1.5 && ok(hi + 0.03); i++) hi += 0.03;
    this.lo = lo; this.hi = hi;
  }
  /** gHead: gravity minus the head's acceleration, in head space (m/s^2). */
  step(dt: number, gHead: V3, damping = 0.9): void {
    const f = this.frame, gl: V3 = [dot(gHead, f.x), dot(gHead, f.y), dot(gHead, f.z)], Rc = this.Rc;
    const subN = Math.max(1, Math.ceil(dt * 240));
    const h = dt / subN;
    for (let i = 0; i < subN; i++) {
      // C(phi) = Rc (sin phi, -cos phi): torque = m g . dC/dphi, dC/dphi = Rc (cos phi, sin phi); I = 1.5 m Rc^2
      const a = (gl[0] * Math.cos(this.phi) + gl[1] * Math.sin(this.phi)) / (1.5 * Rc);
      this.vel = (this.vel + a * h) * Math.pow(damping, 120 * h);
      this.phi += this.vel * h;
      if (this.phi < this.lo) { this.phi = this.lo; this.vel = Math.abs(this.vel) * 0.15; }
      if (this.phi > this.hi) { this.phi = this.hi; this.vel = -Math.abs(this.vel) * 0.15; }
    }
  }
  /** The ring's centre-line points in head space now (for the mesh and the checks). */
  points(n = 24): V3[] { return Array.from({ length: n }, (_, k) => toWorld(this.frame, hoopPoint(this.Rc, 0.2 + (k / (n - 1)) * (Math.PI * 2 - 0.4), this.phi, this.rest.tilt))); }
  /** The rotation (about the item's z, with the channel tilts) that takes the rest mesh to now: item-space rotation. */
  rotation(): { dphi: number } { return { dphi: this.phi - this.rest.phi }; }
}

/** A drop's chain: an open verlet chain from the hole, the ornament's weight at the end, held outside the shell. */
export class DropSim {
  readonly n: number;
  readonly pos: Float64Array;
  readonly prev: Float64Array;
  readonly seg: number;
  private readonly anchor: V3;
  private readonly inv: Float64Array;
  constructor(readonly spec: EarringSpec, readonly frame: Frame, private shell: EarShell, readonly radius = 0.0007) {
    this.n = 6;
    this.seg = spec.size / (this.n - 1);
    this.anchor = toWorld(frame, [0, -0.0014, 0.0012]);
    this.pos = new Float64Array(this.n * 3); this.prev = new Float64Array(this.n * 3);
    const nodes = defaultNodes(spec, 0);
    nodes.forEach((p, i) => { const w = toWorld(frame, p); this.pos.set(w, i * 3); this.prev.set(w, i * 3); });
    this.inv = new Float64Array(this.n).fill(1);
    this.inv[this.n - 1] = 1 / Math.max(1, (earringMass(spec) / 0.04));
    // (the ornament's weight against the links: heavier ends hang straighter)
  }
  setShell(s: EarShell): void { this.shell = s; }
  at(i: number): V3 { return [this.pos[i * 3]!, this.pos[i * 3 + 1]!, this.pos[i * 3 + 2]!]; }
  step(dt: number, gHead: V3, iterations = 4): void {
    const sub = Math.max(1, Math.ceil(dt * 240)), h = dt / sub;
    for (let s = 0; s < sub; s++) {
      for (let i = 1; i < this.n; i++) for (let c = 0; c < 3; c++) {
        const k = i * 3 + c, x = this.pos[k]!, v = (x - this.prev[k]!) * Math.pow(0.96, 120 * h);
        this.prev[k] = x; this.pos[k] = x + v + gHead[c]! * h * h;
      }
      this.pos.set(this.anchor, 0); this.prev.set(this.anchor, 0);
      for (let it = 0; it < iterations; it++) {
        for (let i = 0; i + 1 < this.n; i++) {
          const a = i * 3, b = a + 3, dx = this.pos[b]! - this.pos[a]!, dy = this.pos[b + 1]! - this.pos[a + 1]!, dz = this.pos[b + 2]! - this.pos[a + 2]!, d = Math.hypot(dx, dy, dz) || 1e-9;
          const wa = i === 0 ? 0 : this.inv[i]!, wb = this.inv[i + 1]!, c = (d - this.seg) / d / (wa + wb);
          this.pos[a] = this.pos[a]! + dx * c * wa; this.pos[a + 1] = this.pos[a + 1]! + dy * c * wa; this.pos[a + 2] = this.pos[a + 2]! + dz * c * wa;
          this.pos[b] = this.pos[b]! - dx * c * wb; this.pos[b + 1] = this.pos[b + 1]! - dy * c * wb; this.pos[b + 2] = this.pos[b + 2]! - dz * c * wb;
        }
        for (let i = 2; i < this.n; i++) this.collide(i);
      }
    }
  }
  private collide(i: number): void {
    const p = this.at(i), r = this.radius + (i === this.n - 1 ? 0.0012 : 0);
    for (const field of [this.shell.skin, this.shell.outer]) {
      const d = field(p) - r;
      if (d >= 0) continue;
      const h = 2e-4, g = nrm([field([p[0] + h, p[1], p[2]]) - field([p[0] - h, p[1], p[2]]), field([p[0], p[1] + h, p[2]]) - field([p[0], p[1] - h, p[2]]), field([p[0], p[1], p[2] + h]) - field([p[0], p[1], p[2] - h])]);
      this.pos[i * 3] = p[0] - g[0] * d; this.pos[i * 3 + 1] = p[1] - g[1] * d; this.pos[i * 3 + 2] = p[2] - g[2] * d;
    }
  }
  settle(gHead: V3 = [0, -9.81, 0], steps = 300): void { for (let i = 0; i < steps; i++) this.step(1 / 120, gHead); this.prev.set(this.pos); }
  /** Nodes in item space (for earringParts). */
  itemNodes(): V3[] { return Array.from({ length: this.n }, (_, i) => { const w = sub(this.at(i), this.frame.o); return [dot(w, this.frame.x), dot(w, this.frame.y), dot(w, this.frame.z)] as V3; }); }
  clearance(): number { let m = Infinity; for (let i = 1; i < this.n; i++) { const p = this.at(i); m = Math.min(m, this.shell.skin(p), this.shell.outer(p)); } return m - this.radius; }
}

// ---------------------------------------------------------------- diagnose

export interface BuiltEar {
  readonly side: "L" | "R";
  readonly piercing: Piercing;
  readonly site: Site;
  readonly parts: readonly Part[];
  /** hoop / huggie at rest */
  readonly hoop?: HoopState;
  readonly hoopSim?: HoopSim;
  readonly drop?: DropSim;
  readonly layer: string;
}

/** Part vertices in head space, those beyond the pierced tissue (the post, its back and the head sit in or on it by design). */
function freeVertices(b: BuiltEar, m: MeshArrays, rotate?: (p: V3) => V3): V3[] {
  const out: V3[] = [], t = b.site.thick;
  for (let i = 0; i < m.pos.length; i += 3) {
    let p: V3 = [m.pos[i]!, m.pos[i + 1]!, m.pos[i + 2]!];
    if (Math.hypot(p[0], p[1]) < 0.0034 && p[2] < t / 2 + 0.0004) continue;   // (post, back and the stud's seat)
    if (rotate && Math.hypot(p[0], p[1], p[2]) < exemptRadius(b.piercing.item as EarringSpec, t, b.hoopSim?.rest.tilt[1] ?? 0) + (b.piercing.item as EarringSpec).gauge) continue;   // (a hoop's wire inside its channel)
    if (rotate) p = rotate(p);
    out.push(toWorld(b.site.frame, p));
  }
  return out;
}

export function diagnoseEarring(b: BuiltEar, shell: EarShell, model: EarModel): JewelleryFinding[] {
  const out: JewelleryFinding[] = [], it = `${b.side}.${b.site.name}.${b.piercing.item.kind}`, s = b.piercing.item;
  // the hole sits in the tissue: its distance to the surface, within the tissue's half thickness
  const sd = model.snap(b.site.p);
  out.push(finding("ear.site-on-tissue", it, Math.abs(sd.d) * 1000, b.site.thick * 500 + 1.5, "mm", OWNER.site, { max: true, note: "hole centre to the ear's surface" }));
  // size inside its band
  const kind = s.kind;
  const R = (kind === "hoop" ? [0.014, 0.07] : kind === "huggie" ? [0.007, 0.016] : kind === "stud" ? [0.0015, 0.009] : kind === "drop" ? [0.014, 0.075] : [0.014, 0.04]) as Range;
  out.push(finding("ear.size-in-band", it, s.size >= R[0] - 1e-6 && s.size <= R[1] + 1e-6 ? 1 : 0, 1, "bool", OWNER.seed, { note: `${kind} size ${(s.size * 1000).toFixed(1)} mm, band ${R[0] * 1000}-${R[1] * 1000} mm` }));
  out.push(finding("ear.gauge-in-band", it, s.gauge >= EAR_RANGES.gauge[0] - 1e-6 && s.gauge <= EAR_RANGES.gauge[1] + 1e-6 ? 1 : 0, 1, "bool", OWNER.seed));
  out.push(finding("ear.layer", it, b.layer === "accessory" ? 1 : 0, 1, "bool", OWNER.layer, { note: `layer ${b.layer}` }));
  // the piece clear of skin and of the outer shell (garments), excluding the seat in the tissue
  let skinMin = Infinity, outerMin = Infinity;
  const rot = b.hoopSim ? (p: V3) => hoopRotate(b, p) : undefined;
  for (const p of b.parts) for (const w of freeVertices(b, p, rot)) {
    skinMin = Math.min(skinMin, shell.skin(w));
    outerMin = Math.min(outerMin, shell.outer(w));
  }
  const onEar = b.site.name !== "lobe1" && b.site.name !== "lobe2" && b.site.name !== "lobe3";
  // (a stud's back sits on the skin by design; the check is for penetration beyond the contact tolerance)
  out.push(finding("ear.clear-of-skin", it, (skinMin === Infinity ? 1 : skinMin) * 1000, -0.35, "mm", b.hoopSim ? OWNER.hoop : b.drop ? OWNER.drop : OWNER.build, { note: onEar ? "cartilage site" : "lobe" }));
  out.push(finding("ear.clear-of-outer-shell", it, (outerMin === Infinity ? 1 : outerMin) * 1000, -0.35, "mm", b.hoopSim ? OWNER.hoop : OWNER.drop, { note: "collar, jacket and shoulder" }));
  // floating: the hoop's top wire passes through the hole; a drop's anchor is at the hole
  if (b.hoopSim) {
    const Rc = s.size / 2 + s.gauge / 2, top = hoopRotate(b, [0, -Rc + Rc, 0]);
    out.push(finding("ear.hoop-through-hole", it, Math.hypot(top[0], top[1]) * 1000, 0.5, "mm", OWNER.hoop, { max: true }));
    out.push(finding("ear.hoop-tilt-in-channel", it, Math.abs(b.hoopSim.rest.tilt[0]) * 57.2958, 15.1, "deg", OWNER.hoop, { max: true }));
    // the ring's plane lies along the side of the head (the skin it hangs against): its angle to the lateral axis, at rest
    {
      const f = b.site.frame, hs = b.hoopSim, q = rotY(rotX(rotZ([1, 0, 0], hs.rest.phi), hs.rest.tilt[0]), hs.rest.tilt[1]), nr: V3 = [f.x[0] * q[0] + f.y[0] * q[1] + f.z[0] * q[2], f.x[1] * q[0] + f.y[1] * q[1] + f.z[1] * q[2], f.x[2] * q[0] + f.y[2] * q[1] + f.z[2] * q[2]];
      const ang = Math.acos(Math.min(1, Math.abs(nr[0]))) * 57.2958;   // (head space x is lateral)
      out.push(finding("ear.hoop-plane", it, ang, 20.0, "deg", OWNER.hoop, { max: true, note: "ring plane at its rest swing vs the side of the head (normal vs lateral axis)" }));
    }
    out.push(finding("ear.hoop-solved", it, b.hoop?.valid ? 1 : 0, 1, "bool", OWNER.hoop, { note: "a pose clear of the shell exists" }));
  }
  if (b.drop) {
    const a = b.drop.at(0), h = toWorld(b.site.frame, [0, 0, 0]);
    out.push(finding("ear.drop-anchored", it, Math.hypot(a[0] - h[0], a[1] - h[1], a[2] - h[2]) * 1000, 4, "mm", OWNER.drop, { max: true }));
    out.push(finding("ear.drop-clear", it, b.drop.clearance() * 1000, -0.35, "mm", OWNER.drop));
  }
  return out;
}
function hoopRotate(b: BuiltEar, p: V3): V3 {
  // (the mesh is built unswung and untilted at the hole; the pose is the sim's swing and the rest's channel tilts)
  const h = b.hoopSim!;
  return rotY(rotX(rotZ(p, h.phi), h.rest.tilt[0]), h.rest.tilt[1]);
}
export { hoopRotate };

/** The whole ear set's findings plus the count rules (at most three lobe holes, no two pieces on one site). */
export function diagnoseEarJewellery(e: EarJewellery): JewelleryFinding[] {
  const out: JewelleryFinding[] = [];
  for (const side of ["L", "R"] as const) {
    const sites = e[side].map((p) => p.site);
    out.push(finding("ear.one-piece-per-site", side, new Set(sites).size === sites.length ? 1 : 0, 1, "bool", OWNER.seed));
    out.push(finding("ear.lobe-holes", side, sites.filter((s) => s.startsWith("lobe")).length, 3, "count", OWNER.seed, { max: true }));
    const lobes = sites.filter((s) => s.startsWith("lobe")).sort();
    out.push(finding("ear.lobes-contiguous", side, lobes.every((s, i) => s === `lobe${i + 1}`) ? 1 : 0, 1, "bool", OWNER.seed));
  }
  return out;
}
export { len, flatShade };
