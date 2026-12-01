import assert from "node:assert/strict";
import test from "node:test";
import { createInfo } from "../src/gl/info.ts";
import { createPassProfiler } from "../src/gl/pass-profiler.ts";

function context(gpuSupported: boolean) {
  let active: object | null = null;
  const state = { available: false, disjoint: false, deleted: 0 };
  const gl = {
    TRIANGLES: 4,
    CURRENT_QUERY: 1,
    QUERY_RESULT_AVAILABLE: 2,
    QUERY_RESULT: 3,
    getExtension: () => gpuSupported ? { TIME_ELAPSED_EXT: 100, GPU_DISJOINT_EXT: 101 } : null,
    getParameter: () => state.disjoint,
    createQuery: () => ({}),
    getQuery: () => active,
    beginQuery: (_target: number, query: object) => { assert.equal(active, null); active = query; },
    endQuery: () => { assert.ok(active); active = null; },
    getQueryParameter: (_query: object, parameter: number) => parameter === 2 ? state.available : 750_000,
    deleteQuery: () => { state.deleted++; },
  } as unknown as WebGL2RenderingContext;
  return { gl, state };
}

test("pass counts survive render counter reset and GPU times resolve asynchronously", () => {
  const { gl, state } = context(true);
  const profiler = createPassProfiler(gl);
  const info = createInfo(gl, profiler);
  assert.equal(info.passProfiler?.gpuSupported, true);
  profiler.api.beginFrame();
  const opaque = profiler.begin("opaque")!;
  info.update(30, gl.TRIANGLES, 5);
  info.reset();
  info.update(3, gl.TRIANGLES, 1);
  profiler.end(opaque);
  const scene = profiler.begin("scene")!;
  const nested = profiler.begin("nested")!;
  info.update(6, gl.TRIANGLES, 1);
  profiler.end(nested);
  profiler.end(scene);
  const passes = profiler.api.endFrame();
  assert.deepEqual(passes.map(({ name, calls, tris }) => [name, calls, tris]), [
    ["opaque", 2, 51], ["nested", 1, 2], ["scene", 1, 2],
  ]);
  assert.ok(passes.every((pass) => pass.cpuMs >= 0 && pass.gpuMs === null));
  assert.equal(profiler.api.poll(), 2);
  state.available = true;
  assert.equal(profiler.api.poll(), 0);
  assert.deepEqual(passes.map((pass) => pass.gpuMs), [0.75, null, 0.75]);
  assert.equal(state.deleted, 2);
});

test("pass profiler discards disjoint GPU results and retains CPU samples", () => {
  const { gl, state } = context(true);
  const profiler = createPassProfiler(gl);
  profiler.api.beginFrame();
  profiler.end(profiler.begin("scene")!);
  const passes = profiler.api.endFrame();
  state.available = true;
  state.disjoint = true;
  assert.equal(profiler.api.poll(), 0);
  assert.equal(state.deleted, 1);
  assert.equal(passes[0]?.gpuMs, null);
});

test("pass profiler measures CPU when the timer extension is unavailable", () => {
  const { gl } = context(false);
  const profiler = createPassProfiler(gl);
  assert.equal(profiler.api.gpuSupported, false);
  assert.equal(profiler.begin("outside capture"), undefined);
  profiler.api.beginFrame();
  profiler.end(profiler.begin("scene")!);
  const passes = profiler.api.endFrame();
  assert.equal(passes[0]?.name, "scene");
  assert.equal(passes[0]?.gpuMs, null);
  assert.equal(profiler.api.poll(), 0);
});
