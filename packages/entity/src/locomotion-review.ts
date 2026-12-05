// Locomotion review: is a route walked like a person, or like a script (walk, stop, turn, walk)?
// Bands, measured from posed samples (any host: the pelvis plane position and the soles):
//   dwell          no standstill between waypoints that are not real stops;
//   headingRate    the travel direction turns at a walking pace, not in a corner;
//   headingJerk    ... and smoothly (a corner or a pivot between legs is a jerk spike);
//   startSteps / stopSteps   starts and stops ramp over 1.5-3 steps;
//   turnSteps      steps taken turning on the spot (only for big turns at a standstill);
//   arrival        the feet land on the planned stance (no shuffle after);
//   actionLead     an action at a stop starts before the last foot lands.
import type { GaitStatus } from "./gait-review.ts";

type Side = "left" | "right";
export type LocoP2 = readonly [number, number];
export interface LocoSample {
  /** Seconds. */
  t: number;
  /** Pelvis centre on the ground plane (x, z). */
  pelvis: LocoP2;
  /** Soles (x, z) and whether each is planted. Optional yaw per foot (turn steps). */
  feet: Readonly<Record<Side, { x: number; z: number; planted: boolean; yaw?: number }>>;
  /** The stop's action ramp (0..1), when there is one. */
  action?: number;
}
export interface LocoStop {
  at: LocoP2;
  /** Where each sole should stand on arrival (x, z). */
  stance?: Readonly<Record<Side, LocoP2>>;
  /** The stop has an action (its onset is judged against the last foot landing). */
  action?: boolean;
  /** When the planner arrives there (s): the stance is judged at that moment, before the next leg. */
  time?: number;
}
interface Band { nominal: readonly [number, number]; slack: number; unit: string }
export const LOCOMOTION_NOMINAL = {
  dwell: { nominal: [0, .1], slack: .15, unit: "s" },
  headingRate: { nominal: [0, 1.6], slack: .6, unit: "rad/s" },
  headingJerk: { nominal: [0, 25], slack: 25, unit: "rad/s^3" },
  startSteps: { nominal: [1.5, 3], slack: .5, unit: "steps" },
  stopSteps: { nominal: [1.5, 3], slack: .5, unit: "steps" },
  turnSteps: { nominal: [0, 2], slack: 2, unit: "steps" },
  arrival: { nominal: [0, 2], slack: 2, unit: "cm" },
  actionLead: { nominal: [.1, .7], slack: .1, unit: "s" },
} as const satisfies Record<string, Band>;
export interface LocoMetric { id: keyof typeof LOCOMOTION_NOMINAL; label: string; value: number; status: GaitStatus; nominal: readonly [number, number]; unit: string; detail: string; at?: number }

function status(b: Band, v: number): GaitStatus {
  if (!Number.isFinite(v)) return "n/a";
  const [lo, hi] = b.nominal;
  if (v >= lo && v <= hi) return "ok";
  return v >= lo - b.slack && v <= hi + b.slack ? "amber" : "red";
}
const wrap = (a: number) => Math.atan2(Math.sin(a), Math.cos(a));

/**
 * `stops`: the route's real stops in order (the planned stand points). `turnsAllowed`: turn steps the
 * route is expected to need (big turns at a standstill), added to the turnSteps band's top.
 */
export function locomotionReview(samples: readonly LocoSample[], { stops = [], turnsAllowed = 0 }: { stops?: readonly LocoStop[]; turnsAllowed?: number } = {}) {
  const metrics: LocoMetric[] = [];
  const n = samples.length;
  const add = (id: keyof typeof LOCOMOTION_NOMINAL, label: string, value: number, detail: string, at?: number, band: Band = LOCOMOTION_NOMINAL[id]) =>
    metrics.push({ id, label, value, status: status(band, value), nominal: band.nominal, unit: band.unit, detail, ...(at !== undefined ? { at } : {}) });
  if (n < 3) { for (const id of Object.keys(LOCOMOTION_NOMINAL) as (keyof typeof LOCOMOTION_NOMINAL)[]) add(id, id, NaN, "too few samples"); return { metrics }; }
  const dt = (samples[n - 1]!.t - samples[0]!.t) / (n - 1);
  // A stride (~1 s) window: headings are averaged over it, which removes the sway.
  const win = Math.max(1, Math.round(.5 / dt));
  const speed = samples.map((_, i) => {
    const a = Math.max(0, i - 2), b = Math.min(n - 1, i + 2);
    return Math.hypot(samples[b]!.pelvis[0] - samples[a]!.pelvis[0], samples[b]!.pelvis[1] - samples[a]!.pelvis[1]) / Math.max(1e-9, samples[b]!.t - samples[a]!.t);
  });
  const nearStop = (p: LocoP2) => stops.some(s => Math.hypot(p[0] - s.at[0], p[1] - s.at[1]) < .3);
  // Motion span: first to last moment the pelvis moves.
  const moving = speed.map(v => v > .05);
  const first = moving.indexOf(true), last = moving.lastIndexOf(true);

  // Dwell: the longest standstill inside the motion span away from every real stop.
  let dwell = 0, dwellAt: number | undefined, run = 0;
  for (let i = Math.max(0, first); i <= last; i++) {
    if (!moving[i] && !nearStop(samples[i]!.pelvis)) { run += dt; if (run > dwell) { dwell = run; dwellAt = samples[i]!.t; } } else run = 0;
  }
  add("dwell", "standstill between waypoints that are not stops", first < 0 ? NaN : dwell,
    first < 0 ? "no motion" : `longest ${dwell.toFixed(2)} s${dwellAt !== undefined ? ` ending ${dwellAt.toFixed(2)} s` : ""} (pelvis < 5 cm/s, > 30 cm from a stop)`, dwellAt);

  // Travel heading: the time-average over a stride (+-0.5 s) of the pelvis direction of motion, where it moves at
  // > .4 m/s. Averaging directions (not positions) cancels the sway and keeps the time spent at each heading, so a
  // slower corner reads as a slower heading change (a position chord would follow the fast ends of the window).
  const dir = samples.map((_, i) => {
    const a = samples[Math.max(0, i - 2)]!.pelvis, b = samples[Math.min(n - 1, i + 2)]!.pelvis, d = Math.hypot(b[0] - a[0], b[1] - a[1]);
    return speed[i]! > .4 && d > 1e-6 ? [(b[0] - a[0]) / d, (b[1] - a[1]) / d] as const : undefined;
  });
  const heading: (number | undefined)[] = dir.map((c, i) => {
    if (!c) return undefined;
    let sx = 0, sz = 0;
    for (let j = Math.max(0, i - win); j <= Math.min(n - 1, i + win); j++) { const u = dir[j]; if (u) { sx += u[0]; sz += u[1]; } }
    return Math.atan2(sx, sz);
  });
  // Derivatives over +-0.12 s (a corner shows; the stride-averaged pelvis is smooth between corners).
  const h = Math.max(2, Math.round(.12 / dt));
  const deriv = (f: (number | undefined)[], ang = false) => f.map((_, i) => {
    const a = f[i - h], b = f[i + h];
    return a === undefined || b === undefined ? undefined : (ang ? wrap(b - a) : b - a) / (2 * h * dt);
  });
  const rate = deriv(heading, true), acc = deriv(rate), jerk = deriv(acc);
  const peak = (f: (number | undefined)[]) => f.reduce<{ v: number; i: number }>((m, v, i) => v !== undefined && Math.abs(v) > m.v ? { v: Math.abs(v), i } : m, { v: 0, i: -1 });
  const pr = peak(rate), pj = peak(jerk);
  add("headingRate", "travel heading rate (peak)", pr.i < 0 ? NaN : pr.v, `peak ${pr.v.toFixed(2)} rad/s${pr.i >= 0 ? ` at ${samples[pr.i]!.t.toFixed(2)} s` : ""} (stride-averaged pelvis)`, pr.i >= 0 ? samples[pr.i]!.t : undefined);
  add("headingJerk", "travel heading jerk (peak)", pj.i < 0 ? NaN : pj.v, `peak ${pj.v.toFixed(1)} rad/s^3${pj.i >= 0 ? ` at ${samples[pj.i]!.t.toFixed(2)} s` : ""}`, pj.i >= 0 ? samples[pj.i]!.t : undefined);

  // Foot landings.
  const lands: { i: number; side: Side }[] = [];
  for (let i = 1; i < n; i++) for (const side of ["left", "right"] as const)
    if (samples[i]!.feet[side].planted && !samples[i - 1]!.feet[side].planted) lands.push({ i, side });
  // Bouts of motion (stop to stop): start and stop ramps in steps of the bout's own step time.
  const bouts: [number, number][] = [];
  for (let i = 0; i < n; i++) {
    if (!moving[i]) continue;
    let j = i; while (j + 1 < n && (moving[j + 1] || !nearStop(samples[j + 1]!.pelvis))) j++;
    if (samples[j]!.t - samples[i]!.t > .8) bouts.push([i, j]);
    i = j;
  }
  const startSteps: number[] = [], stopSteps: number[] = [];
  for (const [a, b] of bouts) {
    const vs = speed.slice(a, b + 1).sort((x, y) => x - y), cruise = vs[Math.floor(.9 * (vs.length - 1))]!;
    const inBout = lands.filter(l => l.i >= a && l.i <= b);
    if (inBout.length < 3) continue;
    const stepTime = (samples[inBout.at(-1)!.i]!.t - samples[inBout[0]!.i]!.t) / (inBout.length - 1);
    let up = a; while (up < b && speed[up]! < .9 * cruise) up++;
    let down = b; while (down > a && speed[down]! < .9 * cruise) down--;
    startSteps.push((samples[up]!.t - samples[a]!.t) / stepTime);
    stopSteps.push((samples[b]!.t - samples[down]!.t) / stepTime);
  }
  const worst = (a: number[], band: Band) => a.reduce((w, v) => Math.max(Math.abs(v - band.nominal[0]), Math.abs(v - band.nominal[1])) > Math.max(Math.abs(w - band.nominal[0]), Math.abs(w - band.nominal[1])) && (v < band.nominal[0] || v > band.nominal[1]) ? v : w, a[0] ?? NaN);
  add("startSteps", "start ramp (steps to 90% cruise)", worst(startSteps, LOCOMOTION_NOMINAL.startSteps), `per bout: ${startSteps.map(v => v.toFixed(1)).join(", ") || "-"}`);
  add("stopSteps", "stop ramp (steps from 90% cruise)", worst(stopSteps, LOCOMOTION_NOMINAL.stopSteps), `per bout: ${stopSteps.map(v => v.toFixed(1)).join(", ") || "-"}`);

  // Turn steps: landings at a near standstill that turn the foot > 15 deg from its previous plant.
  const plantYaw: Partial<Record<Side, number>> = {};
  let turns = 0; const turnAt: number[] = [];
  for (const l of lands) {
    const f = samples[l.i]!.feet[l.side], prev = plantYaw[l.side];
    if (f.yaw !== undefined) {
      if (prev !== undefined && speed[l.i]! < .2 && Math.abs(wrap(f.yaw - prev)) > .26) { turns++; turnAt.push(samples[l.i]!.t); }
      plantYaw[l.side] = f.yaw;
    }
  }
  // Spins: BOTH feet planted and turning together at a standstill (a pivot on the spot, not a step-turn; one planted
  // foot pivoting on its ball while the other steps is fine). Each spin counts as 2 turn steps.
  let spins = 0, spinning = false, spinAcc = 0;
  for (let i = 1; i < n; i++) {
    const a = samples[i - 1]!.feet, b = samples[i]!.feet;
    const both = a.left.planted && a.right.planted && b.left.planted && b.right.planted;
    const dl = b.left.yaw !== undefined && a.left.yaw !== undefined ? Math.abs(wrap(b.left.yaw - a.left.yaw)) : 0;
    const dr = b.right.yaw !== undefined && a.right.yaw !== undefined ? Math.abs(wrap(b.right.yaw - a.right.yaw)) : 0;
    if (both && dl > 1e-4 && dr > 1e-4) { spinAcc += Math.min(dl, dr); if (!spinning && spinAcc > .17) { spinning = true; spins++; turnAt.push(samples[i]!.t); } }
    else { spinning = false; spinAcc = 0; }
  }
  turns += 2 * spins;
  const tb = LOCOMOTION_NOMINAL.turnSteps;
  const hasYaw = samples.some(s => s.feet.left.yaw !== undefined);
  add("turnSteps", "turn steps on the spot", hasYaw ? turns : NaN, hasYaw ? `${turns}${spins ? ` (${spins} spin${spins > 1 ? "s" : ""} on both planted feet, 2 each)` : ""}${turnAt.length ? ` at ${turnAt.map(t => t.toFixed(2)).join(", ")} s` : ""} (allowed ${turnsAllowed} for big standstill turns)` : "no foot yaw", undefined,
    { ...tb, nominal: [0, tb.nominal[1] + turnsAllowed] });

  // Arrival: after each stop's last landing, each sole vs its planned stance; and no landing after it settles.
  const errs: number[] = [];
  for (const stop of stops) {
    if (!stop.stance) continue;
    // The sample where the pelvis settles nearest this stop.
    let best = -1, bd = Infinity;
    if (stop.time !== undefined) {
      samples.forEach((s, i) => { const d = Math.abs(s.t - stop.time!); if (d < bd) { bd = d; best = i; } });
      const s = samples[best]!;
      for (const side of ["left", "right"] as const) errs.push(Math.hypot(s.feet[side].x - stop.stance[side][0], s.feet[side].z - stop.stance[side][1]) * 100);
      continue;
    }
    // The LAST settled sample there (after any turn steps on the spot), within 5 cm of the nearest approach.
    samples.forEach((s, i) => { const d = Math.hypot(s.pelvis[0] - stop.at[0], s.pelvis[1] - stop.at[1]) + (moving[i] ? 1 : 0); if (d < bd) bd = d; });
    samples.forEach((s, i) => {
      const d = Math.hypot(s.pelvis[0] - stop.at[0], s.pelvis[1] - stop.at[1]) + (moving[i] ? 1 : 0);
      if (d <= bd + .05 && s.feet.left.planted && s.feet.right.planted && (best < 0 || i === best + 1 || samples[i]!.t - samples[best]!.t < 1.5)) best = i;
    });
    if (best < 0) continue;
    const s = samples[best]!;
    for (const side of ["left", "right"] as const) errs.push(Math.hypot(s.feet[side].x - stop.stance[side][0], s.feet[side].z - stop.stance[side][1]) * 100);
  }
  add("arrival", "arrival foot placement error (worst sole)", errs.length ? Math.max(...errs) : NaN, errs.length ? `per sole (cm): ${errs.map(v => v.toFixed(1)).join(", ")}` : "no planned stances");

  // Action lead: onset (first > 1%) before the last landing preceding it.
  const leads: number[] = [];
  let onset = -1;
  for (let i = 0; i < n; i++) {
    const a = samples[i]!.action ?? 0;
    if (a > .01 && onset < 0) {
      onset = i;
      const after = lands.filter(l => l.i >= i - Math.round(1.2 / dt));
      // The last landing of the approach: the last landing before the pelvis comes to rest after the onset.
      let rest = i; while (rest < n - 1 && moving[rest]) rest++;
      const lastLand = [...after].filter(l => l.i <= rest + Math.round(.3 / dt)).at(-1);
      if (lastLand) leads.push(samples[lastLand.i]!.t - samples[i]!.t);
    }
    if (a <= .01) onset = -1;
  }
  const wantsAction = stops.some(s => s.action);
  add("actionLead", "action onset before the last foot lands", leads.length ? Math.min(...leads) : wantsAction ? -1 : NaN,
    leads.length ? `per action (s): ${leads.map(v => v.toFixed(2)).join(", ")}` : wantsAction ? "an action stop with no action ramp" : "no action");
  return { metrics };
}

export function formatLocoMetric(m: LocoMetric) {
  const tag = m.status === "ok" ? "ok   " : m.status === "amber" ? "AMBER" : m.status === "red" ? "RED  " : "n/a  ";
  const v = Number.isFinite(m.value) ? (Math.abs(m.value) >= 10 ? m.value.toFixed(1) : m.value.toFixed(2)) : "-";
  return `  ${tag} ${m.label}: ${v} ${m.unit} (nominal ${m.nominal[0]}–${m.nominal[1]}) — ${m.detail}`;
}
