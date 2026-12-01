// Frame-budgeted work on the main thread.
//
// A long synchronous job (building a scene, generating meshes, compiling programs) freezes
// the page: no frame is drawn until it returns, so a loading screen stops animating. Write
// the job as a generator that `yield`s between pieces of work, and run it here: the pieces run
// back to back until the slice's budget (default 10 ms) is spent, then the slicer gives the
// browser a frame (it paints, animates, handles input) and carries on. The same generator runs
// to completion synchronously with runSync, so tools and tests see exactly the old behaviour
// and the result never depends on how the work was sliced.
//
//   function* build(): Generator<string | void, Scene> { const a = partA(); yield "part A"; ... return scene; }
//   const scene = await runSliced(build(), { budgetMs: 8, onStep: (label) => bar(label) });
//   const same  = runSync(build());
//
// Yielded values are step labels (or nothing); onStep reports each one with its duration.

export interface SliceOptions {
  /** Work this long (ms) before giving the browser a frame. Default 10. */
  readonly budgetMs?: number;
  /**
   * Called after every step: the value it yielded and how long it took (ms). Return true to give the browser a frame
   * before the next step whatever the budget (say, so a CSS animation it just started is running on the compositor
   * before a step that is known to block for long).
   */
  readonly onStep?: ((label: unknown, ms: number) => void | boolean) | undefined;
  /** Stop between steps (the promise rejects with the signal's reason). */
  readonly signal?: AbortSignal | undefined;
}

type Raf = (cb: (t: number) => void) => number;
const raf = (): Raf | null => {
  const g = globalThis as { requestAnimationFrame?: Raf; document?: { hidden?: boolean } };
  return typeof g.requestAnimationFrame === "function" && !g.document?.hidden ? g.requestAnimationFrame.bind(globalThis) : null;
};

let channel: MessageChannel | null = null;
const queued: (() => void)[] = [];
/** A new task, as soon as possible (MessageChannel: no 4 ms timer clamp), after anything already queued. */
export function nextTask(): Promise<void> {
  return new Promise((resolve) => {
    const si = (globalThis as { setImmediate?: (f: () => void) => unknown }).setImmediate;
    if (typeof si === "function") { si(resolve); return; } // Node, Bun: after I/O and timers, like a browser task
    if (typeof MessageChannel === "undefined") { setTimeout(resolve, 0); return; }
    if (!channel) {
      channel = new MessageChannel();
      channel.port1.onmessage = () => { queued.shift()?.(); };
      (channel.port1 as { unref?: () => void }).unref?.(); // (Node: an idle port must not keep the process alive)
    }
    queued.push(resolve);
    channel.port2.postMessage(0);
  });
}

/**
 * Resolves in a new task just after the browser's next frame has been produced (its animation
 * frame callbacks ran and it painted), so the work that follows has the rest of that frame.
 * Without animation frames (a hidden page, a worker, Node) it is a plain new task.
 */
export function afterPaint(): Promise<void> {
  const r = raf();
  if (!r) return nextTask();
  return new Promise((resolve) => { r(() => { void nextTask().then(resolve); }); });
}

/** A budget clock: `spent()` is true once `budgetMs` has passed since the last `reset()`. */
export interface TimeSlicer {
  readonly budgetMs: number;
  /** Has this slice used its budget? */
  spent(): boolean;
  /** Give the browser a frame if the budget is spent (then start a new slice); otherwise resolve at once. */
  breathe(): Promise<void>;
  /** Give the browser a frame now and start a new slice. */
  pause(): Promise<void>;
  /** Start a new slice. */
  reset(): void;
}

const now = (): number => (typeof performance !== "undefined" ? performance.now() : Date.now());

export function createTimeSlicer(budgetMs = 10): TimeSlicer {
  let start = now();
  const s: TimeSlicer = {
    budgetMs,
    spent: () => now() - start >= budgetMs,
    reset: () => { start = now(); },
    async pause() { await afterPaint(); start = now(); },
    async breathe() { if (s.spent()) await s.pause(); },
  };
  return s;
}

/**
 * For the inner loops of a steps generator: `const due = stepPacer(); for (...) { if (due()) yield "label"; ... }`.
 * due() is true about every `everyMs` of work, so a loop yields often enough to slice well and rarely enough to cost
 * nothing, whatever an iteration costs. The clock is read every `checkEvery` calls (1 for heavy iterations). Yielding
 * never changes what the loop computes, so runSync still gives the same result.
 */
export function stepPacer(everyMs = 4, checkEvery = 16): () => boolean {
  let n = 0, last = now();
  return () => {
    if (++n < checkEvery) return false;
    n = 0;
    const t = now();
    if (t - last < everyMs) return false;
    last = t;
    return true;
  };
}

/**
 * Run a generator's steps across frames: as many steps as fit in each slice's budget, then a
 * frame for the browser. A single step longer than the budget still runs whole (split it with
 * more yields); the slicer only ever pauses between steps. Resolves with the generator's return.
 */
export async function runSliced<T>(steps: Iterator<unknown, T, void>, opts: SliceOptions = {}): Promise<T> {
  const slicer = createTimeSlicer(opts.budgetMs ?? 10);
  const onStep = opts.onStep;
  for (;;) {
    if (opts.signal?.aborted) { steps.return?.(undefined as never); throw opts.signal.reason ?? new Error("aborted"); }
    const t0 = now();
    const r = steps.next();
    if (r.done) return r.value;
    if (onStep && onStep(r.value, now() - t0) === true) await slicer.pause();
    else await slicer.breathe();
  }
}

/** Run a generator's steps to the end, synchronously: the unsliced behaviour, the same result. */
export function runSync<T>(steps: Iterator<unknown, T, void>): T {
  for (;;) { const r = steps.next(); if (r.done) return r.value; }
}
