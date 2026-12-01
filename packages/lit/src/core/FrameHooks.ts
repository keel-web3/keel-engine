// Smart frame, boundary, and effect hook scheduler.
//
// Keeps zone boundaries, time windows, visibility gates, lighting effects, and auxiliary views out
// of monolithic render loops. Each subsystem registers as a declarative hook with:
//   - phase & priority: deterministic execution order
//   - active(ctx): boundary/window gate (skips work cleanly when outside)
//   - onEnter / onLeave: fired ONCE on boundary transitions (instead of polling every frame)
//   - cadence: run every N active frames (e.g. 1 on desktop, 2 on mobile for aux views)
//   - dirty(ctx): optional input-change check to skip redundant updates

export type HookPhase = "camera" | "pose" | "world" | "lighting" | "effects" | "views" | "post";

const PHASE_ORDER: Readonly<Record<HookPhase, number>> = Object.freeze({
  camera: 0,
  pose: 1,
  world: 2,
  lighting: 3,
  effects: 4,
  views: 5,
  post: 6,
});

export interface FrameHook<Ctx> {
  readonly name: string;
  readonly phase: HookPhase;
  /** Lower runs first within the same phase (default 0). */
  readonly priority?: number | undefined;
  /** Optional boundary / visibility / time-window predicate. */
  readonly active?: ((ctx: Ctx) => boolean) | undefined;
  /** Fired once when transitioning from inactive -> active. */
  readonly onEnter?: ((ctx: Ctx) => void) | undefined;
  /** Fired once when transitioning from active -> inactive. */
  readonly onLeave?: ((ctx: Ctx) => void) | undefined;
  /** Optional dirty predicate; when false, `run` is skipped while staying active. */
  readonly dirty?: ((ctx: Ctx) => boolean) | undefined;
  /** Run every N active frames (default 1). Can be updated dynamically per device profile. */
  cadence?: number | undefined;
  /** Work to perform while active. */
  readonly run: (ctx: Ctx) => void;
}

export interface HookStats {
  readonly name: string;
  readonly phase: HookPhase;
  readonly active: boolean;
  readonly runs: number;
  readonly skips: number;
  readonly transitions: number;
}

export interface FrameScheduler<Ctx> {
  register(hook: FrameHook<Ctx>): () => void;
  unregister(name: string): boolean;
  setCadence(name: string, cadence: number): void;
  /** Run every registered hook in deterministic phase + priority order. */
  step(ctx: Ctx): void;
  /** Run only hooks in a specific phase. */
  stepPhase(phase: HookPhase, ctx: Ctx): void;
  /** Reset all boundary states (e.g. after a hard seek or scene reset). */
  reset(): void;
  stats(): readonly HookStats[];
}

interface Entry<Ctx> {
  hook: FrameHook<Ctx>;
  order: number;
  seq: number;
  wasActive: boolean | null;
  activeFrames: number;
  runs: number;
  skips: number;
  transitions: number;
}

export function createFrameScheduler<Ctx>(): FrameScheduler<Ctx> {
  const entries: Entry<Ctx>[] = [];
  const byName = new Map<string, Entry<Ctx>>();
  let seq = 0;
  let sorted = true;

  function ensureSorted(): void {
    if (sorted) return;
    entries.sort((a, b) => a.order - b.order || (a.hook.priority ?? 0) - (b.hook.priority ?? 0) || a.seq - b.seq);
    sorted = true;
  }

  function execEntry(e: Entry<Ctx>, ctx: Ctx): void {
    const h = e.hook;
    const isAct = h.active ? h.active(ctx) : true;
    if (e.wasActive === null) {
      e.wasActive = isAct;
      if (isAct) h.onEnter?.(ctx);
      else h.onLeave?.(ctx);
      e.transitions++;
    } else if (isAct !== e.wasActive) {
      e.wasActive = isAct;
      e.transitions++;
      if (isAct) { e.activeFrames = 0; h.onEnter?.(ctx); }
      else h.onLeave?.(ctx);
    }
    if (!isAct) { e.skips++; return; }
    const cad = Math.max(1, Math.round(h.cadence ?? 1));
    const frameIdx = e.activeFrames++;
    if (cad > 1 && frameIdx % cad !== 0) { e.skips++; return; }
    if (h.dirty && !h.dirty(ctx)) { e.skips++; return; }
    h.run(ctx);
    e.runs++;
  }

  return {
    register(hook) {
      if (byName.has(hook.name)) this.unregister(hook.name);
      const entry: Entry<Ctx> = {
        hook,
        order: PHASE_ORDER[hook.phase],
        seq: seq++,
        wasActive: null,
        activeFrames: 0,
        runs: 0,
        skips: 0,
        transitions: 0,
      };
      entries.push(entry);
      byName.set(hook.name, entry);
      sorted = false;
      return () => { this.unregister(hook.name); };
    },
    unregister(name) {
      const e = byName.get(name);
      if (!e) return false;
      byName.delete(name);
      const i = entries.indexOf(e);
      if (i >= 0) entries.splice(i, 1);
      return true;
    },
    setCadence(name, cadence) {
      const e = byName.get(name);
      if (e) e.hook.cadence = Math.max(1, Math.round(cadence));
    },
    step(ctx) {
      ensureSorted();
      for (let i = 0, l = entries.length; i < l; i++) execEntry(entries[i]!, ctx);
    },
    stepPhase(phase, ctx) {
      ensureSorted();
      const target = PHASE_ORDER[phase];
      for (let i = 0, l = entries.length; i < l; i++) {
        const e = entries[i]!;
        if (e.order === target) execEntry(e, ctx);
        else if (e.order > target) break;
      }
    },
    reset() {
      for (let i = 0, l = entries.length; i < l; i++) {
        const e = entries[i]!;
        e.wasActive = null;
        e.activeFrames = 0;
      }
    },
    stats() {
      ensureSorted();
      return entries.map((e) => ({
        name: e.hook.name,
        phase: e.hook.phase,
        active: e.wasActive === true,
        runs: e.runs,
        skips: e.skips,
        transitions: e.transitions,
      }));
    },
  };
}
