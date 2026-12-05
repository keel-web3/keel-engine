// Gait review: does a walk read as a human walk? Measured on the rendered take, tick by tick.
//
//   const g = gaitReview(samples);       // one sample per fixed tick of a walking span
//   g.metrics                            // cadence, stance %, heel strike / toe off, knee flexion, pelvis bob and
//                                        // rotation, shoulder counter-rotation, arm vs same-side leg, step width,
//                                        // midline crossing, stance skate -- each with value, nominal band, status
//   g.events                             // heel strikes and toe-offs per foot, in ticks
//
// Inputs are world positions with +Y up: the pelvis centre, both hip joints, both shoulders (optional), the
// posed heel and toe of each boot and the ground under it, knee flexion per leg (hip-knee-ankle, degrees), and the
// wrists (optional). Nominal bands are adult level walking (clinical gait norms); a stylised walk may sit outside
// them on purpose, so amber is "look at it", red is "this is not a walk".

export type V3 = readonly [number, number, number];
export type Side = "left" | "right";
export interface GaitSample {
  tick: number;
  seconds: number;
  pelvis: V3;
  hips: Readonly<Record<Side, V3>>;
  shoulders?: Readonly<Record<Side, V3>> | undefined;
  heel: Readonly<Record<Side, V3>>;
  toe: Readonly<Record<Side, V3>>;
  /** Height of what each foot stands on (world Y). */
  ground: Readonly<Record<Side, number>>;
  /** Knee flexion (0 = straight), degrees. */
  knee: Readonly<Record<Side, number>>;
  ankle?: Readonly<Record<Side, V3>> | undefined;
  wrist?: Readonly<Record<Side, V3>> | undefined;
}
export type GaitStatus = "ok" | "amber" | "red" | "n/a";
export interface GaitMetric {
  id: string; label: string; value: number; unit: string;
  /** Nominal band; amber outside it, red outside it widened by `slack`. */
  nominal: readonly [number, number]; slack: number; status: GaitStatus;
  detail: string; tick?: number | undefined;
}
export interface GaitEvent { side: Side; kind: "strike" | "off"; tick: number; seconds: number; first?: "heel" | "toe" | "flat"; last?: "heel" | "toe" | "flat" }

type Band = { readonly nominal: readonly [number, number]; readonly slack: number; readonly unit: string };
export type GaitMode = "walk" | "run";
/**
 * Walking bands: adult level walking at a self-selected speed (Perry & Burnfield, "Gait Analysis", 2nd ed.: cadence
 * ~100-125 steps/min, stance ~60%, loading knee 15-20 deg, swing knee ~60 deg, pelvis bob 4-5 cm, step width 8-12 cm).
 */
export const GAIT_NOMINAL = {
  cadence: { nominal: [100, 125], slack: 15, unit: "steps/min" },
  stance: { nominal: [57, 65], slack: 6, unit: "% of cycle" },
  heelFirst: { nominal: [80, 100], slack: 30, unit: "% of strikes" },
  toeLast: { nominal: [80, 100], slack: 30, unit: "% of toe-offs" },
  kneeLoading: { nominal: [12, 25], slack: 8, unit: "deg" },
  kneeSwing: { nominal: [55, 70], slack: 12, unit: "deg" },
  pelvisBob: { nominal: [3, 5.5], slack: 1.5, unit: "cm" },
  pelvisRotation: { nominal: [6, 16], slack: 4, unit: "deg p-p" },
  shoulderCounter: { nominal: [-1, -.3], slack: .4, unit: "corr" },
  armVsLeg: { nominal: [-1, -.3], slack: .4, unit: "corr" },
  stepWidth: { nominal: [8, 12], slack: 4, unit: "cm" },
  midline: { nominal: [0, 0], slack: 0, unit: "crossings" },
  skate: { nominal: [0, 1.2], slack: .8, unit: "cm" },
} as const satisfies Record<string, Band>;
/**
 * Running bands: recreational running, 2.5-4 m/s (Novacheck, "The biomechanics of running", Gait & Posture 7, 1998;
 * Heiderscheit et al. 2011 for cadence): cadence ~150-185 steps/min, stance ~30-45% with a flight phase (both feet off),
 * swing knee 80-110 deg, mid-stance knee ~35-50 deg, vertical oscillation 5-10 cm, a narrower base. Strike pattern
 * varies (heel or midfoot) and is not judged. Bands are for an adult leg (thigh + shin ~.8-.9 m); a much shorter sculpt
 * would raise cadence roughly with 1/sqrt(leg length).
 */
export const GAIT_NOMINAL_RUN = {
  ...GAIT_NOMINAL,
  cadence: { nominal: [150, 185], slack: 15, unit: "steps/min" },
  stance: { nominal: [30, 45], slack: 5, unit: "% of cycle" },
  heelFirst: { nominal: [0, 100], slack: 0, unit: "% of strikes" },
  kneeLoading: { nominal: [30, 50], slack: 10, unit: "deg" },
  kneeSwing: { nominal: [80, 110], slack: 12, unit: "deg" },
  pelvisBob: { nominal: [5, 10], slack: 2, unit: "cm" },
  stepWidth: { nominal: [0, 8], slack: 4, unit: "cm" },
  skate: { nominal: [0, 1.5], slack: 1, unit: "cm" },
} as const satisfies Record<keyof typeof GAIT_NOMINAL, Band>;

const median = (a: number[]) => { if (!a.length) return NaN; const s = [...a].sort((x, y) => x - y); const m = s.length >> 1; return s.length % 2 ? s[m]! : (s[m - 1]! + s[m]!) / 2; };
const corr = (a: number[], b: number[]) => {
  const n = Math.min(a.length, b.length); if (n < 3) return NaN;
  const ma = a.slice(0, n).reduce((s, x) => s + x, 0) / n, mb = b.slice(0, n).reduce((s, x) => s + x, 0) / n;
  let sab = 0, saa = 0, sbb = 0;
  for (let i = 0; i < n; i++) { const da = a[i]! - ma, db = b[i]! - mb; sab += da * db; saa += da * da; sbb += db * db; }
  return saa > 0 && sbb > 0 ? Math.max(-1, Math.min(1, sab / Math.sqrt(saa * sbb))) : NaN;
};
const flatDir = (v: readonly number[]) => { const l = Math.hypot(v[0]!, v[2]!); return l > 1e-9 ? [v[0]! / l, 0, v[2]! / l] as const : [0, 0, 1] as const; };

function status(m: { nominal: readonly [number, number]; slack: number }, value: number): GaitStatus {
  if (!Number.isFinite(value)) return "n/a";
  if (value >= m.nominal[0] && value <= m.nominal[1]) return "ok";
  return value >= m.nominal[0] - m.slack && value <= m.nominal[1] + m.slack ? "amber" : "red";
}

/** Review one walking span (consecutive fixed ticks). `contact`: how close to the ground a heel/toe counts as down. */
/**
 * `mode`: which band set judges the span. Decide it from the PLANNED motion (the sampler's gait mode or planned speed),
 * never from the measured result, or a broken walk could talk itself into the run bands.
 */
export function gaitReview(samples: readonly GaitSample[], { contact = .012, smooth = .25, mode = "walk" }: { contact?: number; smooth?: number; mode?: GaitMode } = {}) {
  const bands: Record<keyof typeof GAIT_NOMINAL, Band> = mode === "run" ? GAIT_NOMINAL_RUN : GAIT_NOMINAL;
  const n = samples.length;
  const metrics: GaitMetric[] = [];
  const events: GaitEvent[] = [];
  const add = (id: keyof typeof GAIT_NOMINAL, label: string, value: number, detail: string, tick?: number) => {
    const m = bands[id];
    metrics.push({ id, label, value, unit: m.unit, nominal: m.nominal, slack: m.slack, status: status(m, value), detail, tick });
  };
  if (n < 10) return { metrics, events, duration: 0, mode };
  const dt = (samples[n - 1]!.seconds - samples[0]!.seconds) / (n - 1);
  // Travel direction per tick: pelvis velocity over +-smooth seconds.
  const k = Math.max(1, Math.round(smooth / dt));
  const fwd = samples.map((_, i) => {
    const a = samples[Math.max(0, i - k)]!.pelvis, b = samples[Math.min(n - 1, i + k)]!.pelvis;
    return flatDir([b[0] - a[0], 0, b[2] - a[2]]);
  });
  const left = fwd.map(f => [f[2], 0, -f[0]] as const); // up x forward with +Y up
  const along = (i: number, p: V3, o: V3 = samples[i]!.pelvis) => (p[0] - o[0]) * fwd[i]![0] + (p[2] - o[2]) * fwd[i]![2];
  const across = (i: number, p: V3, o: V3 = samples[i]!.pelvis) => (p[0] - o[0]) * left[i]![0] + (p[2] - o[2]) * left[i]![2];

  // Contacts and events.
  const down = { left: [] as boolean[], right: [] as boolean[] };
  const heelDown = { left: [] as boolean[], right: [] as boolean[] }, toeDown = { left: [] as boolean[], right: [] as boolean[] };
  for (const side of ["left", "right"] as const) {
    for (let i = 0; i < n; i++) {
      const s = samples[i]!;
      const h = s.heel[side][1] - s.ground[side] < contact, t = s.toe[side][1] - s.ground[side] < contact;
      heelDown[side].push(h); toeDown[side].push(t); down[side].push(h || t);
    }
    for (let i = 1; i < n; i++) {
      const s = samples[i]!;
      if (down[side][i] && !down[side][i - 1]) events.push({ side, kind: "strike", tick: s.tick, seconds: s.seconds, first: heelDown[side][i] && toeDown[side][i] ? "flat" : heelDown[side][i] ? "heel" : "toe" });
      if (!down[side][i] && down[side][i - 1]) events.push({ side, kind: "off", tick: s.tick, seconds: s.seconds, last: heelDown[side][i - 1] && toeDown[side][i - 1] ? "flat" : toeDown[side][i - 1] ? "toe" : "heel" });
    }
  }
  events.sort((a, b) => a.tick - b.tick);
  const idx = (tick: number) => samples.findIndex(s => s.tick === tick);
  const strikes = events.filter(e => e.kind === "strike"), offs = events.filter(e => e.kind === "off");
  const duration = samples[n - 1]!.seconds - samples[0]!.seconds;

  // Cadence.
  if (strikes.length >= 3) add("cadence", "cadence", 60 * (strikes.length - 1) / (strikes[strikes.length - 1]!.seconds - strikes[0]!.seconds), `${strikes.length} strikes over ${duration.toFixed(2)} s`);
  else add("cadence", "cadence", NaN, `${strikes.length} heel strikes found: no repeating step cycle (feet never lift ${contact * 100} cm, or one long stance)`);
  add("heelFirst", "heel strikes heel-first", strikes.length ? 100 * strikes.filter(e => e.first === "heel").length / strikes.length : NaN,
    strikes.map(e => `${e.side[0]}${e.tick}:${e.first}`).join(" "));
  add("toeLast", "toe-offs off the toe", offs.length ? 100 * offs.filter(e => e.last === "toe").length / offs.length : NaN,
    offs.map(e => `${e.side[0]}${e.tick}:${e.last}`).join(" "));

  // Per foot cycles: strike -> off (stance) -> next strike (swing).
  const stancePct: number[] = [], loading: { v: number; tick: number }[] = [], swingPeak: { v: number; tick: number }[] = [], skate: { v: number; tick: number }[] = [];
  const bobs: number[] = [], pelvisRot: number[] = [];
  for (const side of ["left", "right"] as const) {
    const ss = strikes.filter(e => e.side === side), os = offs.filter(e => e.side === side);
    for (let c = 0; c + 1 < ss.length; c++) {
      const a = idx(ss[c]!.tick), b = idx(ss[c + 1]!.tick);
      const off = os.find(o => o.tick > ss[c]!.tick && o.tick < ss[c + 1]!.tick);
      if (!off) continue;
      const o = idx(off.tick);
      stancePct.push(100 * (o - a) / (b - a));
      // Knee at loading (first quarter of stance), peak in swing.
      let lv = -Infinity, lt = 0; for (let i = a; i <= a + Math.max(1, Math.round((o - a) * .25)); i++) if (samples[i]!.knee[side] > lv) { lv = samples[i]!.knee[side]; lt = samples[i]!.tick; }
      let sv = -Infinity, st = 0; for (let i = o; i < b; i++) if (samples[i]!.knee[side] > sv) { sv = samples[i]!.knee[side]; st = samples[i]!.tick; }
      loading.push({ v: lv, tick: lt }); swingPeak.push({ v: sv, tick: st });
      // Pelvis bob and rotation over the stride.
      let y0 = Infinity, y1 = -Infinity, r0 = Infinity, r1 = -Infinity;
      for (let i = a; i <= b; i++) {
        const s = samples[i]!;
        y0 = Math.min(y0, s.pelvis[1]); y1 = Math.max(y1, s.pelvis[1]);
        const yaw = Math.atan2(along(i, s.hips.left, s.hips.right), across(i, s.hips.left, s.hips.right)) * 180 / Math.PI;
        r0 = Math.min(r0, yaw); r1 = Math.max(r1, yaw);
      }
      bobs.push((y1 - y0) * 100); pelvisRot.push(r1 - r0);
    }
    // Skate: horizontal travel of the foot while heel and toe are both down.
    let start = -1;
    for (let i = 0; i <= n; i++) {
      const flat = i < n && heelDown[side][i] && toeDown[side][i];
      if (flat && start < 0) start = i;
      if (!flat && start >= 0) {
        const p0 = samples[start]!, mid = (s: GaitSample): V3 => [(s.heel[side][0] + s.toe[side][0]) / 2, 0, (s.heel[side][2] + s.toe[side][2]) / 2];
        let worst = 0, wt = p0.tick;
        for (let j = start; j < i; j++) { const d = Math.hypot(mid(samples[j]!)[0] - mid(p0)[0], mid(samples[j]!)[2] - mid(p0)[2]); if (d > worst) { worst = d; wt = samples[j]!.tick; } }
        skate.push({ v: worst * 100, tick: wt });
        start = -1;
      }
    }
  }
  const worstOf = (a: { v: number; tick: number }[], hi = true) => a.reduce((w, x) => (hi ? x.v > w.v : x.v < w.v) ? x : w, a[0] ?? { v: NaN, tick: 0 });
  add("stance", "stance / cycle", median(stancePct), `per cycle: ${stancePct.map(v => v.toFixed(0)).join(", ") || "no complete cycle"}`);
  add("kneeLoading", "knee flexion at loading", median(loading.map(x => x.v)), `per stance: ${loading.map(x => `${x.v.toFixed(0)}@${x.tick}`).join(", ")}`, worstOf(loading, false).tick);
  add("kneeSwing", "knee flexion in swing (peak)", median(swingPeak.map(x => x.v)), `per swing: ${swingPeak.map(x => `${x.v.toFixed(0)}@${x.tick}`).join(", ")}`, worstOf(swingPeak, false).tick);
  add("pelvisBob", "pelvis vertical bob", median(bobs), `per stride (cm): ${bobs.map(v => v.toFixed(1)).join(", ")}`);
  add("pelvisRotation", "pelvis rotation (transverse)", median(pelvisRot), `per stride: ${pelvisRot.map(v => v.toFixed(1)).join(", ")}`);

  // Counter-rotation and arm swing: correlations of the oscillating parts.
  const hipYaw = samples.map((s, i) => Math.atan2(along(i, s.hips.left, s.hips.right), across(i, s.hips.left, s.hips.right)));
  if (samples.every(s => s.shoulders)) {
    const shYaw = samples.map((s, i) => Math.atan2(along(i, s.shoulders!.left, s.shoulders!.right), across(i, s.shoulders!.left, s.shoulders!.right)));
    const amp = (a: number[]) => (Math.max(...a) - Math.min(...a)) * 180 / Math.PI;
    add("shoulderCounter", "shoulders counter-rotate the pelvis", corr(hipYaw, shYaw), `pelvis ${amp(hipYaw).toFixed(1)} deg p-p, shoulders ${amp(shYaw).toFixed(1)} deg p-p (negative = opposite, as walking)`);
  } else add("shoulderCounter", "shoulders counter-rotate the pelvis", NaN, "no shoulder samples");
  if (samples.every(s => s.wrist)) {
    const per = (["left", "right"] as const).map(side => corr(samples.map((s, i) => along(i, s.wrist![side])), samples.map((s, i) => along(i, s.ankle?.[side] ?? s.heel[side]))));
    add("armVsLeg", "arm swings opposite its same-side leg", Math.max(...per.map(v => Number.isFinite(v) ? v : -Infinity)),
      `left ${per[0]!.toFixed(2)}, right ${per[1]!.toFixed(2)} (fore-aft wrist vs same-side ankle; walking is strongly negative)`);
  } else add("armVsLeg", "arm swings opposite its same-side leg", NaN, "no wrist samples");

  // Step width and midline crossing, against the stride-averaged travel line (not the current pelvis or its swaying
  // velocity, which tilt with lateral sway): for each strike, the line through the opposite foot's strikes before and
  // after it (one stride apart) is the travel line; the width is the foot's perpendicular distance from it. The midline
  // is the pelvis averaged over that stride, carried along the same line.
  const foot = (e: GaitEvent): V3 => { const s = samples[idx(e.tick)]!; return [(s.heel[e.side][0] + s.toe[e.side][0]) / 2, 0, (s.heel[e.side][2] + s.toe[e.side][2]) / 2]; };
  const widths: number[] = [];
  const lat: { side: Side; x: number; tick: number }[] = [];
  for (let k = 1; k + 1 < strikes.length; k++) {
    const e = strikes[k]!, a = strikes[k - 1]!, b = strikes[k + 1]!;
    if (a.side === e.side || b.side === e.side || a.side !== b.side) continue;
    const pa = foot(a), pb = foot(b), p = foot(e);
    const d = flatDir([pb[0] - pa[0], 0, pb[2] - pa[2]]), lft = [d[2], 0, -d[0]] as const;
    widths.push(Math.abs((p[0] - pa[0]) * lft[0] + (p[2] - pa[2]) * lft[2]) * 100);
    // Stride-averaged pelvis between the two opposite strikes.
    const i0 = idx(a.tick), i1 = idx(b.tick);
    let mx = 0, mz = 0; for (let i = i0; i <= i1; i++) { mx += samples[i]!.pelvis[0]; mz += samples[i]!.pelvis[2]; }
    mx /= i1 - i0 + 1; mz /= i1 - i0 + 1;
    lat.push({ side: e.side, x: (p[0] - mx) * lft[0] + (p[2] - mz) * lft[2], tick: e.tick });
  }
  add("stepWidth", "step width", median(widths), `per step (cm, against the stride travel line): ${widths.map(v => v.toFixed(1)).join(", ") || "-"}`);
  const crossings = lat.filter(l => (l.side === "left" ? l.x : -l.x) < -.01);
  const worstCross = crossings.reduce((w, l) => Math.abs(l.x) > Math.abs(w?.x ?? 0) ? l : w, crossings[0]);
  add("midline", "feet landing across the midline", lat.length ? crossings.length : NaN,
    crossings.length ? crossings.map(l => `${l.side} ${(Math.abs(l.x) * 100).toFixed(1)}cm over @${l.tick}`).join(", ") : `${lat.length} strikes, all on their own side of the stride-averaged pelvis line`, worstCross?.tick);
  add("skate", "sole skate in stance (worst)", skate.length ? worstOf(skate).v : NaN, `per flat stance (cm): ${skate.map(x => `${x.v.toFixed(1)}@${x.tick}`).join(", ") || "-"}`, worstOf(skate).tick);
  return { metrics, events, duration, mode };
}

export function formatGaitMetric(m: GaitMetric) {
  const v = Number.isFinite(m.value) ? (Math.abs(m.value) < 10 ? m.value.toFixed(2) : m.value.toFixed(1)) : "n/a";
  return `${m.status === "red" ? "RED  " : m.status === "amber" ? "AMBER" : m.status === "ok" ? "ok   " : "n/a  "} ${m.label}: ${v} ${m.unit} (nominal ${m.nominal[0]}–${m.nominal[1]})${m.tick !== undefined ? ` worst tick ${m.tick}` : ""} — ${m.detail}`;
}
