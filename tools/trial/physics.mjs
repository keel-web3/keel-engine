const DT = 1 / 120, SPAWN = [0, 1.2, 0];
const slab = (x0, x1, z0, z1, y = 0.35) => ({ c: [(x0 + x1) / 2, y - 1.5, (z0 + z1) / 2], h: [(x1 - x0) / 2, 1.5, (z1 - z0) / 2], mat: 1 });
const wall = (x, z0, z1, top = 9) => ({ c: [x, (top - 3) / 2, (z0 + z1) / 2], h: [0.25, (top + 3) / 2, (z1 - z0) / 2], yaw: 0.1, mat: 0 });

/** A yard of 64 solids and a rail: a game's level near the body. */
function world() {
  const boxes = [slab(-30, 30, -30, 30)];
  for (let i = 0; i < 40; i += 1) boxes.push(slab(-28 + (i % 8) * 8, -25 + (i % 8) * 8, -28 + Math.floor(i / 8) * 11, -25 + Math.floor(i / 8) * 11, 0.55 + (i % 3) * 0.2));
  for (let i = 0; i < 18; i += 1) boxes.push(wall(i % 2 ? -30 : 30, -30 + i * 3, -28 + i * 3));
  for (let i = 0; i < 5; i += 1) boxes.push({ kind: "wedge", c: [i * 5 - 10, 0.9, 12], h: [2, 0.6, 3], yaw: i * 0.4, lo: 0.1, mat: 1 });
  const rail = Array.from({ length: 12 }, (_, k) => [k * 2 - 11, 1.5 + (k % 2) * 0.2, -6]);
  return { boxes, rails: [rail], waterY: -4, spawn: SPAWN };
}
/** The same turning, jumping walk on both sides. */
function inputs(count) {
  let st = 42, a = 0.7, hold = 0;
  const r = () => { st = (Math.imul(st, 1664525) + 1013904223) >>> 0; return st / 2 ** 32; };
  return Array.from({ length: count }, () => {
    a += (r() - 0.5) * 0.3;
    const jump = r() < 0.02;
    if (jump) hold = Math.floor(r() * 40);
    hold = Math.max(0, hold - 1);
    return { move: [Math.sin(a), Math.cos(a)], jump, hold: hold > 0 };
  });
}
function reset(b) {
  b.pos = [...SPAWN]; b.vel = [0, 0, 0]; b.mode = "air"; b.facing = 0; b.time = 0;
  b.wall = null; b.wallFace = null; b.wallTime = 0; b.rail = null; b.railS = 0; b.railDir = 1; b.coyote = 0; b.buffer = 0; b.sinking = 0;
  b.checkpoint = [...SPAWN]; b.slope = null;
}
const trace = (b, list) => {
  reset(b);
  const out = new Float64Array(list.length * 7);
  list.forEach((input, i) => { b.step(DT, input); out.set(b.pos, i * 7); out.set(b.vel, i * 7 + 3); out[i * 7 + 6] = b.facing; });
  return out;
};

export default {
  id: "keel/physics",
  suites: ["physics"],
  kernels: [{
    name: "createCharacter step",
    workload: "one second of game: 120 steps, 64 solids and a rail, the world made once",
    make(js, glue, kp) {
      const spec = world(), bJs = js.createCharacter(spec), bWasm = glue.createCharacter(spec), list = inputs(120);
      const flat = new Float64Array(list.flatMap((v) => [v.move[0], v.move[1], v.jump ? 1 : 0, v.hold ? 1 : 0])), at = kp.put(flat);
      kp.x.kp_run_prepare(at, list.length, DT, ...SPAWN);
      kp.x.kp_free(at);
      return {
        runJs: () => trace(bJs, list),
        runWasm: () => trace(bWasm, list),
        inner: (m) => kp.x.kp_run_repeat(m),
        // Every field and event of a long walk, not only the pose.
        check() {
          const long = inputs(6000), a = js.createCharacter(spec), b = glue.createCharacter(spec), text = (o) => JSON.stringify({ ...o, step: 0 }, (_, v) => (Object.is(v, -0) ? "-0" : v));
          let events = 0;
          long.forEach((input, i) => {
            a.step(DT, input); b.step(DT, input);
            events += a.events.length;
            if (text(a) !== text(b)) throw new Error(`body differs at step ${i}: ${text(a)} ${text(b)}`);
          });
          return events;
        },
      };
    },
  }, {
    name: "boxDistance",
    workload: "one point to one turned box",
    make(js, glue, kp) {
      const p = [3, 4, 5], box = { c: [-1, 2, 90], h: [2, 1, 3], yaw: 0.4 };
      kp.x.kp_box_prepare(...p, ...box.c, ...box.h, box.yaw);
      return { runJs: () => js.boxDistance(p, box), runWasm: () => glue.boxDistance(p, box), inner: (m) => kp.x.kp_box_repeat(m) };
    },
  }],
};
