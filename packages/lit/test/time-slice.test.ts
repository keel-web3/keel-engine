import test from "node:test";
import assert from "node:assert/strict";
import { createLitRenderer, createTimeSlicer, runSliced, runSync, stepPacer, Stage, Mesh, PerspectiveCamera, box, LitMaterial, FlatMaterial, SunLight } from "../src/index.ts";
import { standIn } from "./gl-stand-in.ts";

function* job(log: string[]): Generator<string, number> {
  let sum = 0;
  for (let i = 0; i < 6; i++) { sum += i * i; log.push(`step ${i}`); yield `step ${i}`; }
  return sum;
}

test("runSliced and runSync run the same steps in the same order to the same result", async () => {
  const a: string[] = [], b: string[] = [];
  const steps: [unknown, number][] = [];
  const sliced = await runSliced(job(a), { budgetMs: 0, onStep: (l, ms) => { steps.push([l, ms]); } });
  const sync = runSync(job(b));
  assert.equal(sliced, 55);
  assert.equal(sync, 55);
  assert.deepEqual(a, b);
  assert.deepEqual(steps.map(([l]) => l), b);
  assert.ok(steps.every(([, ms]) => ms >= 0));
});

test("runSliced gives the event loop a turn when a slice's budget is spent", async () => {
  const order: string[] = [];
  function* slow(): Generator<void, void> {
    for (let i = 0; i < 3; i++) {
      const s = performance.now(); while (performance.now() - s < 6) { /* work */ }
      order.push(`step ${i}`);
      setImmediate(() => order.push(`task after ${i}`));
      yield;
    }
  }
  await runSliced(slow(), { budgetMs: 5 });
  assert.deepEqual(order.slice(0, 4), ["step 0", "task after 0", "step 1", "task after 1"]);
});

test("runSliced stops between steps when aborted", async () => {
  const ac = new AbortController();
  const log: string[] = [];
  const p = runSliced(job(log), { budgetMs: 0, signal: ac.signal, onStep: (l) => { if (l === "step 1") ac.abort(new Error("stop")); } });
  await assert.rejects(p, /stop/);
  assert.deepEqual(log, ["step 0", "step 1"]);
});

test("createTimeSlicer measures its budget from the last reset", async () => {
  const s = createTimeSlicer(1000);
  assert.equal(s.spent(), false);
  const z = createTimeSlicer(0);
  assert.equal(z.spent(), true);
  await z.breathe();
});

function scene(): { stage: Stage; cam: PerspectiveCamera } {
  const stage = new Stage();
  const sun = new SunLight(0xffffff, 1);
  stage.add(sun);
  for (let i = 0; i < 5; i++) {
    const m = i % 2 ? new LitMaterial({ color: 0x336699, roughness: i / 5 }) : new FlatMaterial({ color: 0x993366 });
    if (i === 4) m.transparent = true;
    stage.add(new Mesh(box(1, 1, 1), m));
  }
  const cam = new PerspectiveCamera(50, 1, 0.1, 100);
  cam.position.set(0, 0, 5);
  return { stage, cam };
}

test("compileProgressive makes and first-uses every program without drawing", async () => {
  const s = standIn();
  const renderer = createLitRenderer({ canvas: s.canvas as never, context: s.gl });
  const { stage, cam } = scene();
  const seen: number[] = [];
  const r = await renderer.compileProgressive(stage, cam, { budgetMs: 0, onProgress: (p) => seen.push(p) });
  assert.equal(r.materials, 5);
  assert.ok(r.programs >= 2, `programs ${r.programs}`);
  assert.equal(renderer.pendingPrograms(), 0);
  assert.equal(seen[seen.length - 1], 1);
  assert.equal(s.calls.filter((c) => c[0] === "drawElements" || c[0] === "drawArrays").length, 0);
  // the first use happened (uniform lookups), so the first frame finds the programs ready
  assert.ok(s.calls.some((c) => c[0] === "getActiveUniform"));
});

test("deferUnreadyPrograms skips the draws of programs still linking instead of stalling on them", async () => {
  const s = standIn();
  let linked = false;
  const gpp = s.gl.getProgramParameter.bind(s.gl);
  (s.gl as any).getProgramParameter = (p: WebGLProgram, k: number) => (k === 0x91b1 ? linked : gpp(p, k)); // COMPLETION_STATUS_KHR
  const renderer = createLitRenderer({ canvas: s.canvas as never, context: s.gl });
  const { stage, cam } = scene();
  renderer.deferUnreadyPrograms = true;
  renderer.render(stage, cam);
  const draws = () => s.calls.filter((c) => c[0] === "drawElements" || c[0] === "drawArrays").length;
  assert.equal(draws(), 0);
  assert.ok(renderer.deferredDraws > 0);
  assert.ok(renderer.pendingPrograms() > 0);
  assert.equal(s.calls.filter((c) => c[0] === "getProgramInfoLog").length, 0, "no blocking first use while linking");
  linked = true;
  assert.equal(renderer.pendingPrograms(), 0);
  renderer.render(stage, cam);
  assert.ok(draws() > 0);
  renderer.deferUnreadyPrograms = false;
});

test("firstUseBudgetMs spreads first uses of linked programs over passes; lazyShaderLogs reads no logs on a good link", async () => {
  const s = standIn();
  const renderer = createLitRenderer({ canvas: s.canvas as never, context: s.gl });
  renderer.debug.lazyShaderLogs = true;
  const { stage, cam } = scene();
  renderer.deferUnreadyPrograms = true;
  renderer.firstUseBudgetMs = 0; // nothing may be first-used: every draw waits
  renderer.render(stage, cam);
  const draws = () => s.calls.filter((c) => c[0] === "drawElements" || c[0] === "drawArrays").length;
  assert.equal(draws(), 0);
  assert.ok(renderer.deferredDraws > 0);
  renderer.firstUseBudgetMs = Infinity;
  renderer.resetFirstUseBudget();
  renderer.render(stage, cam);
  assert.ok(draws() > 0);
  assert.equal(s.calls.filter((c) => c[0] === "getProgramInfoLog" || c[0] === "getShaderInfoLog").length, 0);
  renderer.deferUnreadyPrograms = false;
});

test("runSliced gives a frame before the next step when onStep asks", async () => {
  const order: string[] = [];
  function* quick(): Generator<string, void> { for (let i = 0; i < 3; i++) { order.push(`step ${i}`); setImmediate(() => order.push(`task after ${i}`)); yield `s${i}`; } }
  await runSliced(quick(), { budgetMs: 1e9, onStep: (l) => l === "s0" });
  assert.deepEqual(order.slice(0, 3), ["step 0", "task after 0", "step 1"]);
});

test("maxProgramsInFlight keeps a warm-up pass from queueing more links than that", () => {
  const s = standIn();
  let linked = false;
  const gpp = s.gl.getProgramParameter.bind(s.gl);
  (s.gl as any).getProgramParameter = (p: WebGLProgram, k: number) => (k === 0x91b1 ? linked : gpp(p, k));
  const renderer = createLitRenderer({ canvas: s.canvas as never, context: s.gl });
  const { stage, cam } = scene();
  renderer.deferUnreadyPrograms = true;
  renderer.maxProgramsInFlight = 1;
  renderer.resetFirstUseBudget();
  renderer.render(stage, cam);
  assert.equal(renderer.pendingPrograms(), 1);
  linked = true;
  for (let i = 0; i < 6; i++) { renderer.resetFirstUseBudget(); renderer.render(stage, cam); }
  assert.ok(renderer.info.programs!.length >= 2);
  renderer.deferUnreadyPrograms = false;
});

test("stepPacer says yield about every everyMs of work, reading the clock every checkEvery calls", () => {
  const due = stepPacer(2, 1);
  assert.equal(due(), false);
  const s = performance.now(); while (performance.now() - s < 3) { /* work */ }
  assert.equal(due(), true);
  assert.equal(due(), false);
  const sparse = stepPacer(0, 4);
  assert.deepEqual([sparse(), sparse(), sparse(), sparse()], [false, false, false, true]);
});
