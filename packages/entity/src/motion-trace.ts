// Motion troubleshooting for agents (who read text and numbers, not video): a per-beat event log from fixed-tick
// samples, and a cause classifier for one contact violation. Game wiring (which samplers, meshes and anchors) lives in
// the game; see SKYWAY skyway/tools/inspect/motion.ts.
//
//   const tl = createMotionTimeline({ fps: 60, slide: .012 });
//   each tick: tl.tick(tick, { stage, supports: { "sole.left": { on, point, surface }, "hand.right": { on, residual } }, hits })
//   tl.finish() -> events: "t=2.40 tick 144 sole.left planted on ground", "... lifts after 22 ticks, slid 1.6 cm RED", ...
//
//   classifyViolation({ ... measured numbers ... }) -> { cause: "anchor" | "solve" | "pose" | "deformation" | "timing" | "geometry", why }
import type { ContactHit } from "./contact-layers.ts";

export interface SupportState { on: boolean; point?: readonly number[] | undefined; surface?: string | undefined; residual?: number | undefined }
export interface TimelineEvent { tick: number; t: number; kind: "stage" | "support" | "violation"; text: string; red: boolean }
export interface TimelineViolation { rule: string; part: string; object: string; depth: number; worst: number; ticks: [number, number][] }

const cm = (m: number) => `${(m * 100).toFixed(1)} cm`;

export function createMotionTimeline({ fps = 60, slide = .012, ruleName = (h: ContactHit) => h.rule }: { fps?: number; slide?: number; ruleName?: (h: ContactHit) => string } = {}) {
  const events: TimelineEvent[] = [];
  const add = (tick: number, kind: TimelineEvent["kind"], text: string, red = false) => events.push({ tick, t: +(tick / fps).toFixed(3), kind, text, red });
  let stage: string | undefined;
  const supports = new Map<string, { since: number; from: readonly number[] | undefined; slid: number }>();
  const open = new Map<string, { first: number; last: number; max: number; worst: number; object: string }>();
  const violations: TimelineViolation[] = [];
  const close = (key: string, v: { first: number; last: number; max: number; worst: number; object: string }) => {
    const [rule, part] = key.split("\u0000") as [string, string];
    add(v.last, "violation", `${part} ${rule} ends: max ${cm(v.max)} at tick ${v.worst} (${v.first}-${v.last})`, true);
    const x = violations.find(q => q.rule === rule && q.part === part);
    if (x) { x.ticks.push([v.first, v.last]); if (v.max > x.depth) { x.depth = v.max; x.worst = v.worst; } }
    else violations.push({ rule, part, object: v.object, depth: v.max, worst: v.worst, ticks: [[v.first, v.last]] });
  };
  return {
    events, violations,
    /** One fixed tick. `hits`: this tick's contact hits (red ones open/close violation spans); omit on unchecked ticks. */
    tick(tick: number, s: { stage?: string; supports?: Readonly<Record<string, SupportState>>; hits?: readonly ContactHit[]; note?: string }) {
      if (s.stage !== undefined && s.stage !== stage) { add(tick, "stage", `stage ${s.stage} begins`); stage = s.stage; }
      for (const [name, st] of Object.entries(s.supports ?? {})) {
        const was = supports.get(name);
        if (st.on && !was) {
          supports.set(name, { since: tick, from: st.point ? [...st.point] : undefined, slid: 0 });
          add(tick, "support", `${name} ON ${st.surface ?? ""}${st.residual !== undefined ? ` (residual ${cm(st.residual)})` : ""}`.replace(/ +\(/, " ("));
        } else if (st.on && was && st.point && was.from) {
          was.slid = Math.max(was.slid, Math.hypot(st.point[0]! - was.from[0]!, st.point[1]! - was.from[1]!, st.point[2]! - was.from[2]!));
        } else if (!st.on && was) {
          supports.delete(name);
          const red = was.from !== undefined && was.slid > slide;
          add(tick, "support", `${name} OFF after ${tick - was.since} ticks${was.from ? `, slid ${cm(was.slid)} while on${red ? ` RED (> ${cm(slide)})` : ""}` : ""}`, red);
        }
      }
      if (s.note) add(tick, "support", s.note, /RED|NO SUPPORT/.test(s.note));
      if (!s.hits) return;
      const seen = new Set<string>();
      for (const h of s.hits) {
        if (h.status !== "red") continue;
        const key = `${ruleName(h)}\u0000${h.part}`;
        seen.add(key);
        const v = open.get(key);
        if (!v) { open.set(key, { first: tick, last: tick, max: h.depth, worst: tick, object: h.object }); add(tick, "violation", `${h.part} ${ruleName(h)} begins: ${cm(h.depth)} into ${h.object}`, true); }
        else { v.last = tick; if (h.depth > v.max) { v.max = h.depth; v.worst = tick; } }
      }
      for (const [k, v] of open) if (!seen.has(k)) { close(k, v); open.delete(k); }
    },
    finish() {
      for (const [k, v] of open) close(k, v);
      open.clear();
      events.sort((a, b) => a.tick - b.tick);
      return { events, violations };
    },
  };
}

export type ViolationCause = "timing" | "anchor" | "solve" | "pose" | "deformation" | "geometry";
/**
 * The likely owner of one contact violation, from the trace clip -> anchor -> world -> solved pose -> rendered skin.
 * Order: a short red blip on a clip boundary is timing; an authored target already inside the object is the anchor; a
 * solver that misses its target is the solve; bones (with their flesh radius) through the object are the pose (clip
 * keys); clear bones with skin through it are deformation. A pose held a long time against a surface that moved is
 * reported as pose with a geometry note (check the surface too).
 */
export function classifyViolation(m: {
  redTicks: number; onStageBoundary: boolean; tolerance: number;
  /** Depth of the authored target inside the object (m, positive = inside), if the part has a target. */
  anchorDepth?: number | undefined;
  /** Distance from the solved joint to its target (m). */
  solveResidual?: number | undefined;
  /** Depth of the solved bone surface (bone line minus flesh radius) inside the object (m, positive = inside). */
  boneDepth?: number | undefined;
  /** Rendered skin depth (m). */
  skinDepth: number;
}): { cause: ViolationCause; why: string } {
  if (m.onStageBoundary && m.redTicks <= 10) return { cause: "timing", why: `red for ${m.redTicks} ticks on a clip boundary (a blend between clips)` };
  if ((m.anchorDepth ?? -1) > m.tolerance) return { cause: "anchor", why: `the authored target is ${cm(m.anchorDepth!)} inside the object: the solve does what it is told` };
  if ((m.solveResidual ?? 0) > .02) return { cause: "solve", why: `the solved joint ends ${cm(m.solveResidual!)} off its target` };
  if ((m.boneDepth ?? -1) > m.tolerance) return { cause: "pose", why: `the target is clear but the solved bones are ${cm(m.boneDepth!)} inside: the clip keys put them there` };
  if (m.boneDepth === undefined && m.anchorDepth === undefined) return { cause: "pose", why: "no target or bone measure for this part: the clip keys drive it" };
  return { cause: "deformation", why: `target and bones are clear; only the rendered skin is ${cm(m.skinDepth)} inside` };
}
