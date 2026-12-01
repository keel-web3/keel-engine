import test from "node:test";
import assert from "node:assert/strict";
import { createFrameScheduler } from "../src/index.ts";

test("createFrameScheduler orders phases, fires boundary hooks once, and respects cadence", () => {
  const log: string[] = [];
  const sched = createFrameScheduler<{ t: number; inTunnel: boolean }>();

  sched.register({
    name: "post-fx",
    phase: "post",
    run: () => log.push("post"),
  });
  sched.register({
    name: "tunnel-zone",
    phase: "world",
    active: (c) => c.inTunnel,
    onEnter: () => log.push("enter-tunnel"),
    onLeave: () => log.push("leave-tunnel"),
    run: () => log.push("tunnel"),
  });
  sched.register({
    name: "aux-view",
    phase: "views",
    cadence: 2,
    run: () => log.push("aux"),
  });

  sched.step({ t: 0, inTunnel: true });
  sched.step({ t: 1, inTunnel: true });
  sched.step({ t: 2, inTunnel: false });

  assert.deepEqual(log, [
    "enter-tunnel", "tunnel", "aux", "post",
    "tunnel", "post",
    "leave-tunnel", "aux", "post",
  ]);
  const st = Object.fromEntries(sched.stats().map((s) => [s.name, s]));
  assert.equal(st["tunnel-zone"]!.runs, 2);
  assert.equal(st["tunnel-zone"]!.skips, 1);
  assert.equal(st["tunnel-zone"]!.transitions, 2);
  assert.equal(st["aux-view"]!.runs, 2);
  assert.equal(st["aux-view"]!.skips, 1);
});
