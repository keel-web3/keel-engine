// The necklace: a generative accessory program (keel.character@1 accessories.necklace).
//
// A necklace is its length (the jeweller's named lengths are ranges of one primitive), its chain (type, gauge, metal)
// and its pendant (kind, size, mass). Where it sits is never authored: a chain of links with length constraints,
// gravity and the pendant's mass, colliding with the wearer's outer shell (body capsules inflated by the clothing
// stack: it lies over a jacket collar where it crosses one and on skin where the neck is bare), with friction from the
// contact law table, settles where a real one would. The settled rest is cached per outfit; at runtime the chain only
// swings a little about it (walking, the car's motion), a few dozen nodes on a phone.
//
// Render: link geometry up close (cable, curb, rope, box, snake, bead, figaro), a thin tube at mid and a fine line far,
// picked from the screen tier by name (the caller reads SCREEN_TIERS); a contact strip lies under it where it rests.
import { lineBendChord, lineTensileCorrection, resolveFlexibleLine, type FlexibleLineMaterial, type FlexibleLineRecipe } from "../flexible-line.ts";
import { fnv1a32 } from "@keel-engine/core";
import type { Stream } from "@keel-engine/core";
import { choiceStream } from "../species.ts";
import type { RGB } from "./pigment.ts";

export type V3 = readonly [number, number, number];

// ---------------------------------------------------------------- the primitives

/** The named lengths (metres, the chain's full loop): ranges of the one length primitive. */
export const NECKLACE_LENGTHS = {
  collar: [0.3, 0.33],
  choker: [0.35, 0.38],
  princess: [0.42, 0.48],
  matinee: [0.5, 0.6],
  opera: [0.7, 0.86],
} as const;
export type NecklaceLength = keyof typeof NECKLACE_LENGTHS;
export const NECKLACE_LENGTH_NAMES = Object.keys(NECKLACE_LENGTHS) as NecklaceLength[];
/** The named length a loop length falls in (the nearest range when between two). */
export function lengthName(length: number): NecklaceLength {
  let best: NecklaceLength = "princess", bd = Infinity;
  for (const k of NECKLACE_LENGTH_NAMES) {
    const [a, b] = NECKLACE_LENGTHS[k];
    const d = length < a ? a - length : length > b ? length - b : 0;
    if (d < bd) { bd = d; best = k; }
  }
  return best;
}

export const CHAIN_TYPES = ["cable", "curb", "rope", "box", "snake", "bead", "figaro"] as const;
export type ChainType = (typeof CHAIN_TYPES)[number];
/** Gauge: the chain's overall width (m). */
export const CHAIN_GAUGES = { fine: 0.0007, light: 0.0011, medium: 0.0016, heavy: 0.0024 } as const;
export type ChainGauge = keyof typeof CHAIN_GAUGES;

export const NECKLACE_METALS = {
  gold: [0.98, 0.76, 0.36],
  "rose-gold": [0.95, 0.62, 0.5],
  silver: [0.9, 0.9, 0.88],
  platinum: [0.78, 0.78, 0.8],
  "gunmetal": [0.32, 0.32, 0.34],
} as const satisfies Record<string, RGB>;
export type NecklaceMetal = keyof typeof NECKLACE_METALS;

export const PENDANT_KINDS = ["none", "coin", "drop", "bar", "solitaire", "locket", "cross", "initial"] as const;
export type PendantKind = (typeof PENDANT_KINDS)[number];

export interface PendantSpec {
  readonly kind: PendantKind;
  /** its largest dimension (m) */
  readonly size: number;
  /** grams */
  readonly mass: number;
}

export interface NecklaceSpec {
  /** the loop's full length (m); its name is lengthName(length) */
  readonly length: number;
  /** Physical sizing keeps this item's length across wearers. The default
   * fits a named jewelry-chart length to the generated body. */
  readonly sizing?: "physical";
  /** Allow the worn loop to settle lower at the nape in hosts that
   * normally supply a retaining neckline or clasp. */
  readonly drape?: "relaxed";
  readonly chain: ChainType;
  /** overall chain width (m) */
  readonly gauge: number;
  readonly metal: NecklaceMetal;
  readonly line?: FlexibleLineRecipe;
  readonly pendant: PendantSpec;
}

/** Linear density (kg/m) of a chain: solid-metal share of its envelope by type, times the metal's density. */
const FILL: Readonly<Record<ChainType, number>> = { cable: 0.22, curb: 0.3, rope: 0.42, box: 0.26, snake: 0.6, bead: 0.18, figaro: 0.24 };
const DENSITY: Readonly<Record<NecklaceMetal, number>> = { gold: 15600, "rose-gold": 15200, silver: 10400, platinum: 21400, gunmetal: 7900 };   // (14 k gold, 925 silver)
export function chainLinearMass(s: Pick<NecklaceSpec, "chain" | "gauge" | "metal">): number {
  return FILL[s.chain] * s.gauge * s.gauge * DENSITY[s.metal];
}

/**
 * Her saved necklace (owner item, 2026-12-05): a princess chain resting at or just above the collarbones, following the
 * base of the neck, the pendant at or just below the suprasternal notch. Not a choker, not into the cleavage.
 * The same thin gold cable and 15 mm sun coin as the reference. 44 cm, the owner's "about 43-45", a chart length:
 * worn at her neck's fit (NeckLandmarks.fit) so it sits where a 44 cm princess sits on a woman's neck.
 */
export const HER_NECKLACE: NecklaceSpec = {
  length: 0.44, chain: "cable", gauge: CHAIN_GAUGES.light, metal: "gold",
  pendant: { kind: "coin", size: 0.015, mass: 1.6 },
};

// ---------------------------------------------------------------- seeded draws

const S = (seed: unknown, field: string): Stream => choiceStream(seed, field);
const LENGTH_W: Readonly<Record<"f" | "m", readonly (readonly [NecklaceLength, number])[]>> = {
  f: [["collar", 0.04], ["choker", 0.16], ["princess", 0.46], ["matinee", 0.24], ["opera", 0.1]],
  m: [["choker", 0.06], ["princess", 0.3], ["matinee", 0.46], ["opera", 0.18]],
};
const TYPE_W: Readonly<Record<"f" | "m", readonly (readonly [ChainType, number])[]>> = {
  f: [["cable", 0.34], ["box", 0.14], ["rope", 0.12], ["snake", 0.1], ["curb", 0.1], ["figaro", 0.1], ["bead", 0.1]],
  m: [["cable", 0.2], ["curb", 0.3], ["rope", 0.16], ["box", 0.14], ["figaro", 0.12], ["bead", 0.08]],
};
const PENDANT_W: readonly (readonly [PendantKind, number])[] = [["none", 0.3], ["coin", 0.14], ["drop", 0.14], ["bar", 0.1], ["solitaire", 0.12], ["locket", 0.08], ["cross", 0.06], ["initial", 0.06]];
const PENDANT_SIZE: Readonly<Record<PendantKind, readonly [number, number, number]>> = {   // [min, max (m), grams per cm^2 of face]
  none: [0, 0, 0], coin: [0.01, 0.025, 1.6], drop: [0.008, 0.02, 1.2], bar: [0.015, 0.035, 0.9], solitaire: [0.004, 0.008, 2.5],
  locket: [0.015, 0.025, 2.2], cross: [0.012, 0.03, 0.8], initial: [0.01, 0.018, 0.9],
};
const pickW = <T,>(r: Stream, w: readonly (readonly [T, number])[]): T => {
  const tot = w.reduce((s, e) => s + e[1], 0);
  let u = r.f() * tot;
  for (const [v, x] of w) { u -= x; if (u < 0) return v; }
  return w[w.length - 1]![0];
};

/** A seeded necklace, or null (none worn). Each primitive draws its own stream: pinning one never moves another. */
export function seedNecklace(seed: unknown, frame: "f" | "m"): NecklaceSpec | null {
  if (S(seed, "accessories.necklace").f() >= (frame === "f" ? 0.62 : 0.34)) return null;
  const lr = S(seed, "accessories.necklace.length");
  const name = pickW(lr, LENGTH_W[frame]);
  const [a, b] = NECKLACE_LENGTHS[name];
  const length = +(a + (b - a) * lr.f()).toFixed(3);
  const chain = pickW(S(seed, "accessories.necklace.chain"), TYPE_W[frame]);
  const gr = S(seed, "accessories.necklace.gauge");
  const gauges: ChainGauge[] = frame === "f" ? ["fine", "light", "light", "medium"] : ["light", "medium", "medium", "heavy"];
  const gauge = CHAIN_GAUGES[gr.pick(gauges)];
  const mr = S(seed, "accessories.necklace.metal");
  const metal: NecklaceMetal = pickW(mr, [["gold", 0.42], ["silver", 0.28], ["rose-gold", 0.12], ["platinum", 0.1], ["gunmetal", 0.08]]);
  const pr = S(seed, "accessories.necklace.pendant");
  const kind = chain === "snake" && pr.f() < 0.5 ? "none" : pickW(pr, PENDANT_W);
  const [lo, hi, gpc] = PENDANT_SIZE[kind];
  const size = kind === "none" ? 0 : +(lo + (hi - lo) * pr.f()).toFixed(4);
  return { length, chain, gauge, metal, pendant: pendantOf(kind, size, gpc) };
}
function pendantOf(kind: PendantKind, size: number, gpc = PENDANT_SIZE[kind][2]): PendantSpec {
  return { kind, size, mass: kind === "none" ? 0 : +Math.max(0.2, gpc * (size * 100) ** 2 * 0.6).toFixed(2) };
}

const canon = (v: unknown): string => JSON.stringify(v, (_k, x) => (typeof x === "number" ? +x.toFixed(7) : x));
/** The necklace's stage key: what the chain sim and its geometry read (a metal colour is material only). */
export function necklaceKey(s: NecklaceSpec | null): string {
  return fnv1a32(canon(s ? [s.length, s.chain, s.gauge, s.pendant.kind, s.pendant.size, s.pendant.mass, ...(s.line ? [s.line] : []), ...(s.sizing ? [s.sizing] : []), ...(s.drape ? [s.drape] : [])] : null)).toString(16).padStart(8, "0");
}

// ---------------------------------------------------------------- the chain sim

/** The wearer's outer shell (body capsules inflated by the clothing stack), in the chain's space. */
export interface ChainShell {
  /** signed distance (m) to the outermost surface at p: positive outside */
  d(x: number, y: number, z: number): number;
  /** the law-table surface class at p (skin, fabric.leather, ...): picks the friction; absent = skin */
  surface?(x: number, y: number, z: number): string;
  /** the fields d is the min of (skin, a garment, the neck ...): each node freezes a contact per part near it, so a
   *  crease where two meet holds at runtime too; absent = d alone */
  readonly parts?: readonly ((x: number, y: number, z: number) => number)[];
  /** Lightweight signed distance to a deforming layer for runtime contact. */
  readonly posedSkin?: (x:number,y:number,z:number)=>number;
}
export interface Friction { readonly static: number; readonly kinetic: number }
/** Where the chain is put on before it settles: the neck's base, from the body's landmarks. */
export interface NeckLandmarks {
  /** the suprasternal notch (front of the neck's base, on the skin) */
  readonly notch: V3;
  /** C7, the back of the neck's base (on the skin) */
  readonly c7: V3;
  /** the neck's half width at its base (m) */
  readonly halfWidth: number;
  /** Circumference of the measured wearing section in metres. */
  readonly circumferenceM?: number;
  /** Neck circumference assumed by this recipe's length chart (metres). */
  readonly chartCircumferenceM?: number;
  /**
   * The wearer's neck base against the one the chart lengths assume (default 1). A stylised figure's neck can be
   * slimmer than the average the jeweller's chart was written for (a 45 cm princess "at the collarbone" assumes a base
   * of ~36 cm); chart lengths are then worn at this scale, so a princess still reads as a princess on her.
   */
  readonly fit?: number;
}
/** Circumference through samples of the generated wearing surface. */
export function measureNeckLoop(
  axisZ:number,height:number,sideDrop:number,
  radiusAt:(x:number,y:number,z:number)=>number|undefined,
):number|undefined {
  const count=64;
  let perimeter=0,previous:V3|undefined;
  for(let i=0;i<=count;i++){
    const theta=i*2*Math.PI/count, x=Math.sin(theta), z=Math.cos(theta);
    const y=height-sideDrop*(1+z);
    const radius=radiusAt(x,y,axisZ+z);
    if(radius===undefined)return undefined;
    const point:V3=[x*radius,y,axisZ+z*radius];
    if(previous)perimeter+=Math.hypot(point[0]-previous[0],point[1]-previous[1],point[2]-previous[2]);
    previous=point;
  }
  return perimeter;
}

export interface ChainSimOptions {
  /** nodes along the loop (default: one per ~7 mm, at least 32) */
  readonly nodes?: number;
  /** friction for a surface class: the contact law table's pair law (chain metal on that surface) */
  readonly friction: (surface: string) => Friction;
  /** gravity in the chain's space (default 0, -9.81, 0) */
  readonly gravity?: V3;
  /** constraint iterations per runtime substep (default 6) */
  readonly iterations?: number;
  /** Nape contact for a loop retained by a tucked collar. Metres in shell space. */
  readonly napeSupport?: { readonly point: V3; readonly reach: number };
  /** One-sided nape retention, measured down from C7 along gravity.
   * A loop can slide sideways against the shell. The limit fades into
   * the unrestrained side runs over this fraction of the loop per side. */
  readonly napeRetention?: { readonly dropM: number; readonly blendDropM: number; readonly halfArc: number };
  /** Geometry for putting the necklace on around the wearer. The initial
   * curve comes from these neck sections, then gravity and contact settle it. */
  readonly dressingContour?: {
    readonly axisZ: number;
    readonly height: number;
    readonly sideDrop: number;
    readonly radiusAt: (x:number,y:number,z:number) => number | undefined;
  };
  readonly guides?: readonly { readonly phase: number; readonly point: V3; readonly reach: number }[];
  readonly line?: FlexibleLineRecipe;
  /** Dressing height above a folded garment edge, sampled in shell space.
   * Used only to initialize the pose before gravity settles the line. */
  readonly putOnHeight?: (x: number, z: number) => number | undefined;
}

/**
 * The chain: a closed loop of nodes with inextensible links (stretch is corrected, slack bunches as real links do), the
 * pendant a weighted node hung from the front by its bail; every node held outside the shell by the chain's radius,
 * with Coulomb friction on the contact (static sticks, kinetic drags), so it rests where it settles and only swings.
 * Positions are in the space the shell is given in (the caller's torso space); accel is that frame's own acceleration.
 */
/** Frozen contacts per node (a crease between parts; a valley's walls). */
const CONTACTS = 5;

export class ChainSim {
  readonly n: number;
  readonly pos: Float64Array;
  readonly prev: Float64Array;
  /** pendant node (index n), hung from the front node (0) by its bail */
  readonly hasPendant: boolean;
  readonly rest: number;
  readonly radius: number;
  readonly bail: number;
  private readonly inv: Float64Array;
  private readonly contact: Uint8Array;
  private readonly gravity: V3;
  private readonly iterations: number;
  private readonly lineMaterial: FlexibleLineMaterial | undefined;
  private readonly tensionImpulse: Float64Array;
  private readonly bendChord: number;
  private readonly guides: readonly { readonly index: number; readonly point: V3; readonly reach: number }[];
  private readonly napeLimit: { up: V3; nodes: readonly { index: number; floor: number }[] } | undefined;
  private inverseStepSquared = 240 ** 2;
  /** frozen rest (after freeze()): positions, up to CONTACTS contacts per node (kind 1 plane: point + normal; 2 sphere:
   *  centre + radius), tether reach, friction */
  private frozen: { rest: Float64Array; ck: Uint8Array; cp: Float64Array; cn: Float64Array; cr: Float64Array; reach: Float64Array; fs: Float64Array; fk: Float64Array } | null = null;

  readonly spec: NecklaceSpec;
  readonly shell: ChainShell;
  readonly neck: NeckLandmarks;
  readonly opts: ChainSimOptions;
  /** the loop's worn length (m): the spec's chart length at the neck's fit */
  readonly worn: number;

  // (fields declared, not constructor parameter properties: node's strip-types mode runs this file as is)
  constructor(spec: NecklaceSpec, shell: ChainShell, neck: NeckLandmarks, opts: ChainSimOptions) {
    this.spec = spec; this.shell = shell; this.neck = neck; this.opts = opts;
    if (!(spec.length > 0) || !Number.isFinite(spec.length)) throw new RangeError("Invalid necklace length");
    if (neck.circumferenceM !== undefined && (!Number.isFinite(neck.circumferenceM) || neck.circumferenceM <= 0)) {
      throw new RangeError("Invalid neck circumference");
    }
    // Chart sizing leaves room for the links to turn around the measured
    // section. Physical item sizes retain the exact authored loop length.
    const minimum = neck.circumferenceM === undefined
      ? 2 * Math.PI * neck.halfWidth * 1.08 : neck.circumferenceM * 1.055 + Math.PI * spec.gauge;
    const requested = neck.circumferenceM === undefined || neck.chartCircumferenceM === undefined
      ? spec.length * (neck.fit ?? 1)
      : neck.circumferenceM + (spec.length - neck.chartCircumferenceM);
    const chartFit = Math.max(requested, minimum);
    this.worn = spec.sizing === "physical" ? spec.length : chartFit;
    this.n = Math.max(32, opts.nodes ?? Math.round(this.worn / 0.007));
    this.rest = this.worn / this.n;
    this.radius = spec.gauge / 2;
    this.hasPendant = spec.pendant.kind !== "none";
    // Size is the full height. The physical centre hangs below the
    // top edge, with room for the small loop that meets the chain.
    this.bail = this.hasPendant ? Math.max(.0025, spec.pendant.size * .55) : 0;
    const m = this.n + (this.hasPendant ? 1 : 0);
    this.pos = new Float64Array(m * 3);
    this.prev = new Float64Array(m * 3);
    this.contact = new Uint8Array(m);
    // inverse masses: links share the chain's mass; the pendant is heavy against them
    const line = opts.line ?? spec.line;
    this.lineMaterial = line ? resolveFlexibleLine(line) : undefined;
    this.tensionImpulse = new Float64Array(m);
    this.bendChord = lineBendChord(this.rest, this.lineMaterial?.bendRadiusM ?? 0);
    const link = Math.max(1e-6, (this.lineMaterial?.massPerM ?? chainLinearMass(spec)) * this.rest);
    this.inv = new Float64Array(m).fill(1 / link);
    // (the pendant's weight pulls the front into its V; in the constraints it counts at most 8 links, past which a
    // position solver stops converging and the links stretch: 8 already holds the front where the full mass would)
    if (this.hasPendant) this.inv[this.n] = 1 / Math.min(8 * link, Math.max(link, spec.pendant.mass / 1000));
    this.gravity = opts.gravity ?? [0, -9.81, 0];
    this.iterations = opts.iterations ?? 6;
    const nape = opts.napeSupport;
    if (nape && (!nape.point.every(Number.isFinite) || !Number.isFinite(nape.reach) || nape.reach < 0)) {
      throw new RangeError("Invalid necklace nape support");
    }
    this.guides = [...(nape ? [{ ...nape, phase: .5 }] : []), ...(opts.guides ?? [])].map(guide => {
      if (!Number.isFinite(guide.phase) || guide.phase < 0 || guide.phase >= 1 || !guide.point.every(Number.isFinite)
          || !Number.isFinite(guide.reach) || guide.reach < 0) throw new RangeError("Invalid necklace contact guide");
      return { index: Math.round(this.n * guide.phase) % this.n, point: guide.point, reach: guide.reach };
    });
    const band=opts.dressingContour;
    if(band && (![band.axisZ,band.height,band.sideDrop].every(Number.isFinite) || band.sideDrop<0)){
      throw new RangeError("Invalid necklace nape contact band");
    }
    const retention = opts.napeRetention;
    const gravityLength = Math.hypot(...this.gravity);
    if (retention && (!Number.isFinite(retention.dropM) || retention.dropM < 0
      || !Number.isFinite(retention.blendDropM) || retention.blendDropM < 0
      || !Number.isFinite(retention.halfArc) || retention.halfArc <= 0 || retention.halfArc >= .25)) {
      throw new RangeError("Invalid necklace nape retention");
    }
    if (retention && gravityLength > 1e-9 && spec.drape !== "relaxed") {
      const up = scl(this.gravity, -1 / gravityLength);
      const base = dot(up, neck.c7) - retention.dropM;
      const nodes = [];
      for (let i = 0; i < this.n; i++) {
        const u = Math.abs(i / this.n - .5) / retention.halfArc;
        if (u < 1) nodes.push({ index: i * 3, floor: base - retention.blendDropM * u * u });
      }
      this.napeLimit = { up, nodes };
    }
    this.putOn();
  }

  /**
   * Put on: the loop dropped over the head onto the neck's base: a ring through C7 at the back and round the sides of
   * the neck, its front toward the notch, in a plane tilted as the neck's base is. Any slack is left forward, so
   * gravity and the shell, not the author, decide where it rests.
   */
  private putOn(): void {
    const { notch, c7, halfWidth } = this.neck;
    const depth = Math.hypot(notch[1] - c7[1], notch[2] - c7[2]) / 2;
    const fz = (notch[2] - c7[2]) / (2 * depth), fy = (notch[1] - c7[1]) / (2 * depth);
    let a = halfWidth + 0.012 + this.radius, b = depth + 0.01;
    const per = (aa: number, bb: number) => Math.PI * (3 * (aa + bb) - Math.sqrt((3 * aa + bb) * (aa + 3 * bb)));
    for (let it = 0; it < 60 && per(a, b) < this.worn; it++) b *= 1.03;
    // (shorter than the ring round the neck's base: a choker, put on smaller; the shell pushes it out and up the neck)
    const k0 = Math.min(1, this.worn / per(a, b)); a *= k0; b *= k0;
    const cz = c7[2] + fz * b, cy = c7[1] + fy * b + 0.01, cx = (notch[0] + c7[0]) / 2;
    for (let i = 0; i < this.n; i++) {
      const th = (i / this.n) * Math.PI * 2, f = Math.cos(th);   // f 1: the front
      const drop = Math.max(0, f) ** 2 * Math.max(0, b - depth) * 0.8;
      const x = cx + Math.sin(th) * a, z = cz + fz * f * b;
      const y = cy + fy * f * b - drop;
      const support = this.opts.putOnHeight?.(x,z);
      this.set(i, [x, support === undefined ? y : Math.max(y,support+this.radius), z]);
    }
    if (this.hasPendant) { const p = this.at(0); this.set(this.n, [p[0], p[1] - this.bail, p[2] + 0.002]); }
    this.putOnContour();
    this.retainNape();
    // (pushed out of the shell where the ring started inside it, then at rest: a push left in prev would be a velocity of
    // centimetres per substep and throw the chain off her)
    for (let k = 0; k < this.count; k++) this.collide(k, true);
    this.supportGuides();
    this.prev.set(this.pos);
  }

  at(i: number): V3 { return [this.pos[i * 3]!, this.pos[i * 3 + 1]!, this.pos[i * 3 + 2]!]; }
  private set(i: number, p: V3): void { this.pos[i * 3] = p[0]; this.pos[i * 3 + 1] = p[1]; this.pos[i * 3 + 2] = p[2]; }
  get count(): number { return this.n + (this.hasPendant ? 1 : 0); }
  private rad(k: number): number { return k === this.n ? Math.max(this.radius, this.spec.pendant.size * .12, .0006) : this.radius; }

  /** The shell's outward normal at p. */
  normal(x: number, y: number, z: number): V3 {
    const h = 2e-4, s = this.shell;
    const g: [number, number, number] = [s.d(x + h, y, z) - s.d(x - h, y, z), s.d(x, y + h, z) - s.d(x, y - h, z), s.d(x, y, z + h) - s.d(x, y, z - h)];
    const l = Math.hypot(g[0], g[1], g[2]) || 1;
    return [g[0] / l, g[1] / l, g[2] / l];
  }

  /**
   * Hold node k outside the shell by its radius (frozen: outside its contact plane). With friction: Coulomb on the
   * substep's motion along the surface, the push as the normal load (static sticks, kinetic drags).
   */
  private collide(k: number, noFriction = false): void {
    const i = k * 3, x = this.pos[i]!, y = this.pos[i + 1]!, z = this.pos[i + 2]!, r = this.rad(k) + 0.00005;
    // (the pendant, the one node that swings free and far: always against the full shell, a dozen field reads a frame)
    const F = k === this.n ? null : this.frozen;
    let pen: number, nx: number, ny: number, nz: number, fs: number, fk: number;
    if (F) {
      // (each of the node's contacts in turn; the push and the friction along the deepest)
      pen = 0; nx = 0; ny = 1; nz = 0;
      let px0 = x, py0 = y, pz0 = z;
      for (let c = k * CONTACTS; c < (k + 1) * CONTACTS; c++) {
        const kind = F.ck[c]!; if (!kind) continue;
        const j = c * 3;
        let qx: number, qy: number, qz: number, pc: number;
        if (kind === 2) {
          const dx = px0 - F.cp[j]!, dy = py0 - F.cp[j + 1]!, dz = pz0 - F.cp[j + 2]!, l = Math.sqrt(dx * dx + dy * dy + dz * dz) || 1;
          qx = dx / l; qy = dy / l; qz = dz / l; pc = F.cr[c]! + r - l;
        } else {
          qx = F.cn[j]!; qy = F.cn[j + 1]!; qz = F.cn[j + 2]!;
          pc = r - ((px0 - F.cp[j]!) * qx + (py0 - F.cp[j + 1]!) * qy + (pz0 - F.cp[j + 2]!) * qz);
        }
        if (pc <= 0) continue;
        px0 += qx * pc; py0 += qy * pc; pz0 += qz * pc;
        if (pc > pen) { pen = pc; nx = qx; ny = qy; nz = qz; }
      }
      const posedSkin=this.shell.posedSkin;
      if(posedSkin){
        const depth=r-posedSkin(px0,py0,pz0);
        if(depth>0){
          const h=.00025;
          const [qx,qy,qz]=nrm([
            posedSkin(px0+h,py0,pz0)-posedSkin(px0-h,py0,pz0),
            posedSkin(px0,py0+h,pz0)-posedSkin(px0,py0-h,pz0),
            posedSkin(px0,py0,pz0+h)-posedSkin(px0,py0,pz0-h),
          ]);
          px0+=qx*depth;py0+=qy*depth;pz0+=qz*depth;
          if(depth>pen){pen=depth;nx=qx;ny=qy;nz=qz;}
        }
      }
      if (pen <= 0) { this.contact[k] = 0; return; }
      fs = F.fs[k]!; fk = F.fk[k]!;
      this.pos[i] = px0 - nx * pen; this.pos[i + 1] = py0 - ny * pen; this.pos[i + 2] = pz0 - nz * pen;   // (the deepest's push is added back below)
    } else {
      pen = r - this.shell.d(x, y, z);
      if (pen <= 0) { this.contact[k] = 0; return; }
      const n = this.normal(x, y, z); nx = n[0]; ny = n[1]; nz = n[2];
      const f = this.opts.friction(this.shell.surface?.(x, y, z) ?? "skin");
      fs = f.static; fk = f.kinetic;
    }
    const px = this.pos[i]! + (F ? nx * pen : nx * pen) * 1, py = this.pos[i + 1]! + ny * pen, pz = this.pos[i + 2]! + nz * pen;
    this.contact[k] = 1;
    if (noFriction) { this.pos[i] = px; this.pos[i + 1] = py; this.pos[i + 2] = pz; return; }
    const vx = px - this.prev[i]!, vy = py - this.prev[i + 1]!, vz = pz - this.prev[i + 2]!;
    const vn = vx * nx + vy * ny + vz * nz;
    const tx = vx - vn * nx, ty = vy - vn * ny, tz = vz - vn * nz, tl = Math.sqrt(tx * tx + ty * ty + tz * tz);
    const frictionScale = this.lineMaterial?.contactFrictionScale ?? 1;
    const k2 = tl < 1e-12 ? 0 : tl <= fs * pen * frictionScale ? 1 : Math.min(1, (fk * pen * frictionScale) / tl);
    this.pos[i] = px - tx * k2; this.pos[i + 1] = py - ty * k2; this.pos[i + 2] = pz - tz * k2;
  }

  private link(a: number, b: number, len: number): void {
    const ia = a * 3, ib = b * 3;
    const dx = this.pos[ib]! - this.pos[ia]!, dy = this.pos[ib + 1]! - this.pos[ia + 1]!, dz = this.pos[ib + 2]! - this.pos[ia + 2]!;
    const distance = Math.hypot(dx,dy,dz);
    if (distance < 1e-12) return;
    const slot = b === this.n ? this.n : a;
    const previous = this.lineMaterial ? this.tensionImpulse[slot]! : 0;
    if (distance <= len && previous === 0) return;
    const wa = this.inv[a]!, wb = this.inv[b]!;
    const alpha = this.lineMaterial ? len / this.lineMaterial.axialRigidityN * this.inverseStepSquared : 0;
    const impulse = lineTensileCorrection(distance - len, wa + wb, alpha, previous);
    this.tensionImpulse[slot] += impulse;
    const c = impulse / distance;
    this.pos[ia] = this.pos[ia]! + dx * c * wa; this.pos[ia + 1] = this.pos[ia + 1]! + dy * c * wa; this.pos[ia + 2] = this.pos[ia + 2]! + dz * c * wa;
    this.pos[ib] = this.pos[ib]! - dx * c * wb; this.pos[ib + 1] = this.pos[ib + 1]! - dy * c * wb; this.pos[ib + 2] = this.pos[ib + 2]! - dz * c * wb;
  }

  private limitBend(): void {
    const min = this.bendChord;
    if (!min) return;
    for (let i=0;i<this.n;i++) {
      const j=(i+2)%this.n, a=i*3, b=j*3;
      const dx=this.pos[b]!-this.pos[a]!, dy=this.pos[b+1]!-this.pos[a+1]!, dz=this.pos[b+2]!-this.pos[a+2]!;
      const squared=dx*dx+dy*dy+dz*dz;
      if(squared>=min*min || squared<1e-18)continue;
      const distance=Math.sqrt(squared), wa=this.inv[i]!, wb=this.inv[j]!;
      const move=.36*(min-distance)/(distance*(wa+wb));
      this.pos[a]-=dx*move*wa;this.pos[a+1]-=dy*move*wa;this.pos[a+2]-=dz*move*wa;
      this.pos[b]+=dx*move*wb;this.pos[b+1]+=dy*move*wb;this.pos[b+2]+=dz*move*wb;
    }
  }

  /** Frozen: each node within its reach of its rest (friction holds what rests on her; what hangs free swings). */
  private tether(k: number): void {
    const F = this.frozen!; const i = k * 3, R = F.reach[k]!;
    const dx = this.pos[i]! - F.rest[i]!, dy = this.pos[i + 1]! - F.rest[i + 1]!, dz = this.pos[i + 2]! - F.rest[i + 2]!, d2 = dx * dx + dy * dy + dz * dz;
    if (d2 <= R * R) return;
    const d = Math.sqrt(d2);
    const c = R / d;
    this.pos[i] = F.rest[i]! + dx * c; this.pos[i + 1] = F.rest[i + 1]! + dy * c; this.pos[i + 2] = F.rest[i + 2]! + dz * c;
  }

  private retainNape(): void {
    const limit = this.napeLimit;
    if (!limit) return;
    const [x, y, z] = limit.up;
    for (const { index, floor } of limit.nodes) {
      const lift = floor - (this.pos[index]! * x + this.pos[index + 1]! * y + this.pos[index + 2]! * z);
      if (lift <= 0) continue;
      this.pos[index] += x * lift;
      this.pos[index + 1] += y * lift;
      this.pos[index + 2] += z * lift;
    }
  }

  private putOnContour(): void {
    const band=this.opts.dressingContour;
    if(!band||this.spec.drape==="relaxed")return;
    const samples=128;
    const curve:Array<[number,number,number]>=[];
    const lengths=new Float64Array(samples+1);
    const update=(sag:number)=>{
      for(let k=0;k<=samples;k++){
        const angle=k*2*Math.PI/samples;
        const forward=Math.cos(angle), x=Math.sin(angle);
        const front=Math.max(0,forward);
        const y=band.height-band.sideDrop*(1+forward)-sag*front*front;
        const skin=band.radiusAt(x,y,band.axisZ+forward)??this.neck.halfWidth;
        const radius=skin+this.radius+.0008;
        const p:[number,number,number]=[radius*x,y,band.axisZ+radius*forward];
        curve[k]=p;
        if(k>0){
          const prev=curve[k-1]!;
          lengths[k]=lengths[k-1]!+Math.hypot(p[0]-prev[0],p[1]-prev[1],p[2]-prev[2]);
        }
      }
      return lengths[samples]!;
    };
    let lo=0,hi=this.worn*.5;
    for(let k=0;k<12;k++){
      const mid=(lo+hi)*.5;
      if(update(mid)<this.worn)lo=mid;else hi=mid;
    }
    const length=update((lo+hi)*.5);
    for(let k=0,j=1;k<this.n;k++){
      const at=k*length/this.n;
      while(j<samples&&lengths[j]!<at)j++;
      const a=curve[j-1]!,b=curve[j]!;
      const f=(at-lengths[j-1]!)/Math.max(1e-9,lengths[j]!-lengths[j-1]!);
      this.set(k,[a[0]+(b[0]-a[0])*f,a[1]+(b[1]-a[1])*f,a[2]+(b[2]-a[2])*f]);
    }
    if(this.hasPendant){
      const p=this.at(0);
      this.set(this.n,[p[0],p[1]-this.bail,p[2]+.002]);
    }
  }

  private supportGuides(): void {
    for(const { index, point, reach } of this.guides) {
      const i = index*3, [x,y,z] = point;
      const dx=this.pos[i]!-x, dy=this.pos[i+1]!-y, dz=this.pos[i+2]!-z;
      const distance=Math.hypot(dx,dy,dz);
      if(distance<=reach)continue;
      const scale=reach/distance;
      this.pos[i]=x+dx*scale; this.pos[i+1]=y+dy*scale; this.pos[i+2]=z+dz*scale;
    }
  }

  /** Peak tensile force estimate in newtons from the last solver substep. */
  tension(): { peakN: number; span: number; strain: number; overReviewLimit: boolean } {
    let peakN=0, span=0;
    for(let i=0;i<this.count;i++){
      const value=this.tensionImpulse[i]!*this.inverseStepSquared;
      if(value>peakN){peakN=value;span=i;}
    }
    return {peakN,span,strain:this.stretch(),overReviewLimit:peakN>((this.opts.line ?? this.spec.line)?.reviewTensionN ?? Infinity)};
  }

  private solve(iterations: number, friction: boolean): void {
    const m = this.count;
    for (let it = 0; it < iterations; it++) {
      // (alternate sweeps so the correction doesn't drift round the loop)
      if (it & 1) for (let k = this.n - 1; k >= 0; k--) this.link(k, (k + 1) % this.n, this.rest);
      else for (let k = 0; k < this.n; k++) this.link(k, (k + 1) % this.n, this.rest);
      if (this.hasPendant) this.link(0, this.n, this.bail);
      this.limitBend();
      if (this.frozen) for (let k = 0; k < m; k++) this.tether(k);
      this.retainNape();
      // (friction once, mid-solve; the passes after it give the links the last word)
      for (let k = 0; k < m; k++) this.collide(k, !friction || it !== iterations >> 1);
      this.supportGuides();
    }
  }

  private substep(dt: number, accel: V3, damping: number, iterations: number, friction = true): void {
    const m3 = this.count * 3, g = this.gravity, P = this.pos, Q = this.prev;
    this.inverseStepSquared = 1/(dt*dt);
    this.tensionImpulse.fill(0);
    const ax = (g[0] - accel[0]) * dt * dt, ay = (g[1] - accel[1]) * dt * dt, az = (g[2] - accel[2]) * dt * dt;
    for (let i = 0; i < m3; i += 3) {
      const x = P[i]!, y = P[i + 1]!, z = P[i + 2]!;
      P[i] = x + (x - Q[i]!) * damping + ax; P[i + 1] = y + (y - Q[i + 1]!) * damping + ay; P[i + 2] = z + (z - Q[i + 2]!) * damping + az;
      Q[i] = x; Q[i + 1] = y; Q[i + 2] = z;
    }
    this.solve(iterations, friction);
  }

  /**
   * One step of dt seconds. accel: the chain's frame's own acceleration in the frame's axes (the torso's, from walking
   * or the car): the chain feels gravity minus it. damping: velocity kept per 1/120 s (air and the links' friction).
   * Substeps of 1/120 s (frozen: the tethers and planes hold the rest, so the solver's sag never accumulates).
   */
  step(dt: number, accel: V3 = [0, 0, 0], damping = 0.97, iterations = this.iterations): void {
    const sub = Math.max(1, Math.ceil(dt * (this.frozen ? 120 : 240) - 1e-9));
    for (let k = 0; k < sub; k++) this.substep(dt / sub, accel, damping ** (120 * dt / sub), iterations);
  }

  /**
   * Settle from put-on to rest against the full shell, then relax: gravity-free passes that take the solver's residual
   * sag out of the links (the chain rests at its true length). Returns the steps taken.
   */
  settle(maxSteps = 1600, tol = 1e-6): number {
    let s = 0;
    for (; s < maxSteps; s++) {
      this.substep(1 / 240, [0, 0, 0], 0.93, 30);
      let mv = 0;
      for (let i = 0; i < this.pos.length; i++) mv = Math.max(mv, Math.abs(this.pos[i]! - this.prev[i]!));
      if (s > 120 && mv < tol) break;
    }
    for (let r = 0; r < 40 && this.stretch() > 0.003; r++) { this.prev.set(this.pos); this.tensionImpulse.fill(0); this.solve(20, false); }
    this.prev.set(this.pos);
    return s + 1;
  }

  /**
   * Freeze the rest for runtime: each node's contact plane (the shell's surface point and normal under it), its
   * friction, and its reach: a node friction holds on her moves a millimetre or two; one hanging free swings, more
   * the farther it hangs from where the chain last touches. The runtime never reads the shell again: a few dozen
   * nodes against planes, the phone's cost.
   */
  freeze(maxReach = 0.01): void {
    const m = this.count, rest = this.pos.slice(), reach = new Float64Array(m), fs = new Float64Array(m), fk = new Float64Array(m), touch = new Uint8Array(m);
    const ck = new Uint8Array(m * CONTACTS), cp = new Float64Array(m * CONTACTS * 3), cn = new Float64Array(m * CONTACTS * 3), cr = new Float64Array(m * CONTACTS);
    for (let k = 0; k < m; k++) {
      const i = k * 3, x = rest[i]!, y = rest[i + 1]!, z = rest[i + 2]!, d = this.shell.d(x, y, z);
      const f = this.opts.friction(this.shell.surface?.(x, y, z) ?? "skin");
      fs[k] = f.static; fk[k] = f.kinetic;
      touch[k] = d - this.rad(k) < 0.0006 ? 1 : 0;
    }
    // arc distance (m) from each loop node to the nearest touching one: its reach
    const n = this.n, gap = new Float64Array(n).fill(Infinity);
    for (let k = 0; k < n; k++) if (touch[k]) gap[k] = 0;
    for (let pass = 0; pass < 2; pass++) for (let s = 0; s < 2 * n; s++) {
      const k = pass ? (2 * n - s) % n : s % n, j = pass ? (k + 1) % n : (k - 1 + n) % n;
      gap[k] = Math.min(gap[k]!, gap[j]! + this.rest);
    }
    for (let k = 0; k < n; k++) reach[k] = Math.min(maxReach, 0.0015 + 0.35 * (Number.isFinite(gap[k]!) ? gap[k]! : maxReach));
    if (this.hasPendant) reach[n] = Math.min(maxReach * 1.5, reach[0]! + this.bail * 0.6);
    // contacts: each part of the shell the node could reach (its distance within reach + 3 mm), nearest first
    const parts = this.shell.parts ?? [(x: number, y: number, z: number) => this.shell.d(x, y, z)];
    const grad = (fn: (x: number, y: number, z: number) => number, x: number, y: number, z: number): V3 => {
      const h = 2e-4; return nrm([fn(x + h, y, z) - fn(x - h, y, z), fn(x, y + h, z) - fn(x, y - h, z), fn(x, y, z + h) - fn(x, y, z - h)]);
    };
    for (let k = 0; k < m; k++) {
      const i = k * 3, x = rest[i]!, y = rest[i + 1]!, z = rest[i + 2]!;
      // (the nearest part always: a pendant hanging off her chest at rest still meets it when it swings in)
      const near = parts.map((fn) => ({ fn, d: fn(x, y, z) })).sort((a, b) => a.d - b.d).filter((e, c) => c === 0 || e.d < reach[k]! + this.rad(k) + 0.003).slice(0, CONTACTS);
      let used = 0;
      const plane = (px: number, py: number, pz: number, q: V3) => {
        if (used >= CONTACTS) return;
        const ci = k * CONTACTS + used++, j = ci * 3;
        ck[ci] = 1; cp[j] = px; cp[j + 1] = py; cp[j + 2] = pz; cn[j] = q[0]; cn[j + 1] = q[1]; cn[j + 2] = q[2];
      };
      near.forEach((e) => {
        if (used >= CONTACTS) return;
        const nn = grad(e.fn, x, y, z);
        if (!(Math.abs(nn[0]) + Math.abs(nn[1]) + Math.abs(nn[2]) > 0.5)) return;   // (a saturated field far off: no contact)
        const ci = k * CONTACTS + used, j = ci * 3;
        const spx = x - nn[0] * e.d, spy = y - nn[1] * e.d, spz = z - nn[2] * e.d;
        // the patch's sharpest convex curvature: normals 4 mm away along two tangents, how fast they turn away from n
        const t1 = Math.abs(nn[1]) < 0.9 ? nrm(crs(nn, [0, 1, 0])) : nrm(crs(nn, [1, 0, 0])), t2 = crs(nn, t1), h = 0.004;
        let kap = Infinity;
        const concave: V3[] = [];
        for (const t of [t1, t2]) for (const sg of [1, -1]) {
          const q = grad(e.fn, spx + t[0] * h * sg, spy + t[1] * h * sg, spz + t[2] * h * sg);
          // (convex: the normal there leans away along +t; the least turn of the four bounds the sphere: never fatter
          // than the surface in any direction)
          const kk = (q[0] * t[0] + q[1] * t[1] + q[2] * t[2]) * sg / h;
          kap = Math.min(kap, kk);
          if (kk < -2) concave.push([t[0] * sg, t[1] * sg, t[2] * sg]);
        }
        used++;
        if (kap > 4) { const R = 1 / kap; ck[ci] = 2; cr[ci] = R; cp[j] = spx - nn[0] * R; cp[j + 1] = spy - nn[1] * R; cp[j + 2] = spz - nn[2] * R; }
        else { ck[ci] = 1; cp[j] = spx; cp[j + 1] = spy; cp[j + 2] = spz; cn[j] = nn[0]; cn[j + 1] = nn[1]; cn[j + 2] = nn[2]; }
        // (a valley (the sternum between the bust, a fold): the tangent planes of its walls at the node's reach, so a
        // node sliding across it meets the rising side instead of passing under it)
        for (const t of concave) {
          const R = reach[k]! + 0.002, qx = spx + t[0] * R, qy = spy + t[1] * R, qz = spz + t[2] * R;
          let wx = qx, wy = qy, wz = qz;
          for (let it = 0; it < 3; it++) { const dd = e.fn(wx, wy, wz), g = grad(e.fn, wx, wy, wz); wx -= g[0] * dd; wy -= g[1] * dd; wz -= g[2] * dd; }
          plane(wx, wy, wz, grad(e.fn, wx, wy, wz));
        }
      });
    }
    this.frozen = { rest, ck, cp, cn, cr, reach, fs, fk };
  }
  get isFrozen(): boolean { return this.frozen !== null; }

  /** The worst link stretch now (fraction of a link's length): the solver's convergence. */
  stretch(): number {
    let w = 0;
    for (let k = 0; k < this.n; k++) { const a = this.at(k), b = this.at((k + 1) % this.n); w = Math.max(w, Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) / this.rest - 1); }
    return w;
  }

  /** The rest state, for the per-outfit cache. */
  snapshot(): Float64Array { return this.pos.slice(); }
  restore(s: Float64Array): void { this.pos.set(s); this.prev.set(s); this.tensionImpulse.fill(0); }

  /** The chain's deepest point against the full shell: min over nodes of (shell distance - radius); >= 0 is outside. */
  clearance(): { min: number; at: number } {
    let min = Infinity, at = -1;
    for (let k = 0; k < this.count; k++) {
      const [x, y, z] = this.at(k), d = this.shell.d(x, y, z) - this.rad(k);
      if (d < min) { min = d; at = k; }
    }
    return { min, at };
  }

  /** The loop's points (closed; the pendant node excluded). */
  curve(): V3[] { return Array.from({ length: this.n }, (_, k) => this.at(k)); }
  /** The pendant's hang: its bail point, centre and the direction it hangs. */
  pendant(): { bail: V3; centre: V3; down: V3 } | null {
    if (!this.hasPendant) return null;
    const b = this.at(0), c = this.at(this.n), d: V3 = [c[0] - b[0], c[1] - b[1], c[2] - b[2]], l = Math.hypot(d[0], d[1], d[2]) || 1;
    return { bail: b, centre: c, down: [d[0] / l, d[1] / l, d[2] / l] };
  }
  /** Read the shell classes that received the line, and its height around the neck. */
  contactSummary(nearM = .002) {
    if (!Number.isFinite(nearM) || nearM < 0) throw new RangeError("Invalid contact probe distance");
    const bySurface: Record<string, number> = Object.create(null);
    const [nx, , nz] = scl(addv(this.neck.notch, this.neck.c7), .5);
    let minY = Infinity, maxY = -Infinity, turns = 0;
    for (let i = 0; i < this.n; i++) {
      const [x,y,z] = this.at(i), next = this.at((i+1)%this.n);
      const a=Math.atan2(x-nx,z-nz), b=Math.atan2(next[0]-nx,next[2]-nz);
      turns += Math.atan2(Math.sin(b-a),Math.cos(b-a));
      minY = Math.min(minY,y); maxY = Math.max(maxY,y);
      if (this.shell.d(x,y,z) - this.radius <= nearM) {
        const surface = this.shell.surface?.(x,y,z) ?? "skin";
        bySurface[surface] = (bySurface[surface] ?? 0) + 1;
      }
    }
    return { bySurface, minY, maxY, turns: Math.round(turns/(2*Math.PI)) };
  }

  /** Whether node k touched the shell in the last pass (for the contact strip). */
  touching(k: number): boolean { return this.contact[k] === 1; }
}

// ---------------------------------------------------------------- geometry

export type NecklaceTier = "hero" | "mid" | "far";
export interface MeshArrays { pos: number[]; nor: number[]; ix: number[] }

/** A closed centripetal Catmull-Rom resample of the loop at `step` metres. */
/**
 * Points every `step` along the closed loop (Catmull-Rom through it). length: the loop length the count is taken from
 * (default the polyline's own): a mesh's topology must be a function of the recipe, not of where the chain settled (a
 * settled loop's polyline length moves with its slack and the solver's stretch), so the meshes pass the worn length.
 */
export function resampleLoop(pts: readonly V3[], step: number, length?: number): V3[] {
  const n = pts.length;
  const P = (i: number) => pts[((i % n) + n) % n]!;
  const segLen = (i: number) => { const a = P(i), b = P(i + 1); return Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]); };
  let L = 0; for (let i = 0; i < n; i++) L += segLen(i);
  const out: V3[] = [];
  const m = Math.max(8, Math.round((length ?? L) / step));
  let seg = 0, acc = 0;
  for (let k = 0; k < m; k++) {
    const s = (k / m) * L;
    while (acc + segLen(seg) < s && seg < n - 1) { acc += segLen(seg); seg++; }
    const t = Math.min(1, (s - acc) / (segLen(seg) || 1));
    const p0 = P(seg - 1), p1 = P(seg), p2 = P(seg + 1), p3 = P(seg + 2);
    const t2 = t * t, t3 = t2 * t;
    const c = (a: number, b: number, cc: number, d: number) => 0.5 * (2 * b + (-a + cc) * t + (2 * a - 5 * b + 4 * cc - d) * t2 + (-a + 3 * b - 3 * cc + d) * t3);
    out.push([c(p0[0], p1[0], p2[0], p3[0]), c(p0[1], p1[1], p2[1], p3[1]), c(p0[2], p1[2], p2[2], p3[2])]);
  }
  return out;
}

const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const addv = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const scl = (a: V3, s: number): V3 => [a[0] * s, a[1] * s, a[2] * s];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const crs = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const nrm = (a: V3): V3 => { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };

/** Frames along the closed loop: tangent, and a normal kept off the body (outward from the loop's centre), binormal. */
function frames(pts: readonly V3[]): { t: V3; n: V3; b: V3 }[] {
  const n = pts.length;
  const c = scl(pts.reduce((s, p) => addv(s, p), [0, 0, 0] as V3), 1 / n);
  return pts.map((p, i) => {
    const t = nrm(sub(pts[(i + 1) % n]!, pts[(i - 1 + n) % n]!));
    let o = sub(p, c); o = sub(o, scl(t, dot(o, t)));
    const nn = nrm(dot(o, o) > 1e-12 ? o : crs(t, [0, 1, 0]));
    return { t, n: nn, b: crs(t, nn) };
  });
}

function tube(out: MeshArrays, pts: readonly V3[], r: number, sides: number, closed: boolean): void {
  const F = frames(pts), base = out.pos.length / 3, m = pts.length;
  for (let i = 0; i < m; i++) for (let s = 0; s < sides; s++) {
    const a = (s / sides) * Math.PI * 2, d = addv(scl(F[i]!.n, Math.cos(a)), scl(F[i]!.b, Math.sin(a)));
    out.pos.push(...addv(pts[i]!, scl(d, r))); out.nor.push(...d);
  }
  const segs = closed ? m : m - 1;
  for (let i = 0; i < segs; i++) for (let s = 0; s < sides; s++) {
    const a = base + i * sides + s, b = base + i * sides + ((s + 1) % sides), c = base + ((i + 1) % m) * sides + s, d = base + ((i + 1) % m) * sides + ((s + 1) % sides);
    out.ix.push(a, c, b, b, c, d);
  }
}

/** One torus link: centre, its long axis (along the chain) and its plane's normal; outer length L, wire radius w, width W. */
function torusLink(out: MeshArrays, c: V3, ax: V3, pn: V3, L: number, W: number, w: number, seg = 8, ring = 4, flat = 1): void {
  const side = crs(pn, ax), base = out.pos.length / 3;
  const ra = L / 2 - w, rb = W / 2 - w;
  for (let i = 0; i < seg; i++) {
    const u = (i / seg) * Math.PI * 2, cu = Math.cos(u), su = Math.sin(u);
    const ctr = addv(c, addv(scl(ax, cu * ra), scl(side, su * rb)));
    const radial = nrm(addv(scl(ax, cu * rb), scl(side, su * ra)));
    for (let j = 0; j < ring; j++) {
      const v = (j / ring) * Math.PI * 2;
      // (flat < 1: the wire's section squashed across the link's plane, as a curb's filed links are)
      out.pos.push(...addv(ctr, addv(scl(radial, Math.cos(v) * w), scl(pn, Math.sin(v) * w * flat))));
      out.nor.push(...nrm(addv(scl(radial, Math.cos(v) * flat), scl(pn, Math.sin(v)))));
    }
  }
  for (let i = 0; i < seg; i++) for (let j = 0; j < ring; j++) {
    const a = base + i * ring + j, b = base + i * ring + ((j + 1) % ring), cc = base + ((i + 1) % seg) * ring + j, d = base + ((i + 1) % seg) * ring + ((j + 1) % ring);
    out.ix.push(a, cc, b, b, cc, d);
  }
}

function sphere(out: MeshArrays, c: V3, r: number, seg = 6): void {
  const base = out.pos.length / 3;
  for (let i = 0; i <= seg; i++) for (let j = 0; j < seg; j++) {
    const th = (i / seg) * Math.PI, ph = (j / seg) * Math.PI * 2;
    const d: V3 = [Math.sin(th) * Math.cos(ph), Math.cos(th), Math.sin(th) * Math.sin(ph)];
    out.pos.push(...addv(c, scl(d, r))); out.nor.push(...d);
  }
  for (let i = 0; i < seg; i++) for (let j = 0; j < seg; j++) {
    const a = base + i * seg + j, b = base + i * seg + ((j + 1) % seg), cc = base + (i + 1) * seg + j, d = base + (i + 1) * seg + ((j + 1) % seg);
    out.ix.push(a, cc, b, b, cc, d);
  }
}

/** Link pitch (m along the chain) and shape per type, from the gauge. */
export function linkPitch(chain: ChainType, gauge: number): number {
  return gauge * ({ cable: 1.05, curb: 0.9, rope: 0.9, box: 0.95, snake: 0.5, bead: 1.6, figaro: 1.0 } as const)[chain];
}

/** Move a rendering sample out of the same contact shell as the chain.
 * The smooth drawn links can cross a surface between two settled nodes. */
export function clearChainSample(point: V3, shell: ChainShell, clearance: number): V3 {
  let [x,y,z] = point;
  const h=.0003;
  for(let i=0;i<4;i++){
    const gap=clearance-shell.d(x,y,z);
    if(!(gap>1e-5))break;
    const grad:V3=[shell.d(x+h,y,z)-shell.d(x-h,y,z),shell.d(x,y+h,z)-shell.d(x,y-h,z),shell.d(x,y,z+h)-shell.d(x,y,z-h)];
    const length=Math.hypot(...grad);
    if(length<1e-10)break;
    const step=Math.min(gap,.003)/length;
    x+=grad[0]*step;y+=grad[1]*step;z+=grad[2]*step;
  }
  return [x,y,z];
}

/**
 * The chain's mesh for a tier. hero: its links (cable / curb / rope / box / snake / bead / figaro); mid: a smooth tube of
 * the gauge; far: a fine line (3 sides, at least `minFar` thick so it never breaks up below a pixel).
 */
/** length: the loop's worn length (ChainSim.worn): the link and ring counts from it, so one recipe on one body is one
 *  topology wherever the chain settled. */
export function chainMesh(curve: readonly V3[], spec: NecklaceSpec, tier: NecklaceTier, minFar = 0, length?: number, contact?: ChainShell): MeshArrays {
  const out: MeshArrays = { pos: [], nor: [], ix: [] };
  const g = spec.gauge;
  const sampled = (step: number, radius: number) => {
    const path=resampleLoop(curve,step,length);
    return contact ? path.map(point=>clearChainSample(point,contact,radius+.00015)) : path;
  };
  if (tier === "far") { const radius=Math.max(g * .4,minFar); tube(out, sampled(.008,radius), radius, 3, true); return out; }
  if (tier === "mid") { tube(out,sampled(.004,g*.42),g*.42,5,true); return out; }
  const pitch = linkPitch(spec.chain, g);
  const pts = sampled(pitch,g*.5);
  const F = frames(pts);
  const w = g * ({ cable: 0.16, curb: 0.17, rope: 0.2, box: 0.14, snake: 0.5, bead: 0.12, figaro: 0.16 } as const)[spec.chain];
  for (let i = 0; i < pts.length; i++) {
    const f = F[i]!, p = pts[i]!;
    switch (spec.chain) {
      case "cable": {   // round links, each turned 90 degrees to the last
        const pn = i & 1 ? f.n : f.b;
        torusLink(out, p, f.t, pn, pitch * 1.55, g, w);
        break;
      }
      case "curb": {   // twisted links that lie flat: each turned ~25 degrees off the face, alternating
        const a = (i & 1 ? 1 : -1) * 0.45, pn = nrm(addv(scl(f.n, Math.cos(a)), scl(f.b, Math.sin(a))));
        torusLink(out, p, f.t, pn, pitch * 1.7, g, w, 8, 4, 0.7);
        break;
      }
      case "rope": {   // a helix of short links: two strands read as a twisted rope
        const a = i * 1.1, pn = nrm(addv(scl(f.n, Math.cos(a)), scl(f.b, Math.sin(a))));
        torusLink(out, p, nrm(addv(f.t, scl(pn, 0.5))), crs(f.t, pn), pitch * 1.6, g * 0.7, w);
        break;
      }
      case "box": {   // square links: a four-sided ring
        torusLink(out, p, f.t, i & 1 ? f.n : f.b, pitch * 1.4, g, w, 4, 4);
        break;
      }
      case "figaro": {   // three short round links and one long
        const long = i % 4 === 3, pn = i & 1 ? f.n : f.b;
        torusLink(out, p, f.t, pn, pitch * (long ? 2.6 : 1.5), g, w);
        break;
      }
      case "bead": {   // beads on a fine wire
        if (i % 2 === 0) sphere(out, p, g * 0.5);
        break;
      }
      case "snake":
        break;
    }
  }
  if (spec.chain === "snake") tube(out, pts, g * 0.5, 8, true);
  if (spec.chain === "bead") tube(out, resampleLoop(curve, 0.003, length), g * 0.12, 4, true);
  return out;
}

/**
 * The contact strip under the chain where it rests on the shell: a ribbon on the surface, `width` wide, its alpha
 * (in the `a` array) 1 at the chain and 0 at the ribbon's edges and wherever the chain stands off the surface.
 * Lift: how far off the surface the ribbon is drawn (above the skin, below the chain).
 */
export function contactStrip(curve: readonly V3[], shell: ChainShell, width: number, lift = 0.00015, reach = 0.0025, length?: number): MeshArrays & { a: number[] } {
  const pts = resampleLoop(curve, 0.002, length), n = pts.length;
  const out = { pos: [] as number[], nor: [] as number[], ix: [] as number[], a: [] as number[] };
  const grad = (p: V3): V3 => { const h = 2e-4; return nrm([shell.d(p[0] + h, p[1], p[2]) - shell.d(p[0] - h, p[1], p[2]), shell.d(p[0], p[1] + h, p[2]) - shell.d(p[0], p[1] - h, p[2]), shell.d(p[0], p[1], p[2] + h) - shell.d(p[0], p[1], p[2] - h)]); };
  const C = [-1, -0.5, 0, 0.5, 1];
  for (let i = 0; i < n; i++) {
    const p = pts[i]!, t = nrm(sub(pts[(i + 1) % n]!, pts[(i - 1 + n) % n]!));
    const d0 = shell.d(p[0], p[1], p[2]);
    const on = d0 < -reach ? 0 : Math.max(0, Math.min(1, 1 - d0 / reach));
    for (const c of C) {
      let q = p;
      const nn = grad(q), side = nrm(crs(nn, t));
      q = addv(q, scl(side, c * width / 2));
      const before = q;
      let visible = on;
      for (let it = 0; it < 4 && visible > 0; it++) {
        const d = shell.d(q[0],q[1],q[2])-lift;
        if (!Number.isFinite(d) || Math.abs(d)>reach) { visible=0; break; }
        q = sub(q,scl(grad(q),d));
      }
      if (Math.hypot(...sub(q,before)) > reach*1.5) visible=0;
      if (!visible) q=before;
      const g = grad(q);
      out.pos.push(...q); out.nor.push(...g); out.a.push(visible * (1 - c * c) ** 1.5);
    }
  }
  const k = C.length;
  for (let i = 0; i < n; i++) for (let j = 0; j < k - 1; j++) {
    const a = i * k + j, b = i * k + j + 1, c = ((i + 1) % n) * k + j, d = ((i + 1) % n) * k + j + 1;
    if (out.a[a]! || out.a[b]! || out.a[c]! || out.a[d]!) out.ix.push(a, c, b, b, c, d);
  }
  return out;
}

/** The pendant's rest frame from the sim: centre, its face normal (off the body), and its up (toward the bail). */
export function pendantFrame(sim: ChainSim): { centre: V3; face: V3; up: V3 } | null {
  const p = sim.pendant();
  if (!p) return null;
  const sh = sim.shell, c = p.centre, h = 2e-4;
  const g = nrm([sh.d(c[0] + h, c[1], c[2]) - sh.d(c[0] - h, c[1], c[2]), sh.d(c[0], c[1] + h, c[2]) - sh.d(c[0], c[1] - h, c[2]), sh.d(c[0], c[1], c[2] + h) - sh.d(c[0], c[1], c[2] - h)]);
  // The bail hangs mostly under gravity. A steep collar lip can turn the
  // collision normal sideways, so take only a part of its tilt into the face.
  const up = nrm([-p.down[0] * .3, .76 - p.down[1] * .24, -p.down[2] * .3]);
  const toward: V3 = [g[0] * .35, g[1] * .26, .78 + g[2] * .22];
  const face = nrm(sub(toward, scl(up, dot(toward, up))));
  return { centre: sub(p.bail, scl(up, sim.bail)), face, up };
}

/** Field paths for the catalogue (accessories.necklace.*). */
export const NECKLACE_FIELDS = ["accessories.necklace", "accessories.necklace.length", "accessories.necklace.chain", "accessories.necklace.gauge", "accessories.necklace.metal", "accessories.necklace.pendant"] as const;
