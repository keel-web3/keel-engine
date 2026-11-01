const PAD = { axes: [0.4, -0.7, 0.3, 0.1], buttons: [1, { pressed: false }, null, 0, 0, 0.9, 0, 0, 0, 0, { pressed: true }] };
const padBytes = () => {
  const f = new Float64Array(4 + PAD.buttons.length * 2);
  f.set(PAD.axes);
  PAD.buttons.forEach((b, i) => { const k = 4 + i * 2; if (typeof b === "number") { f[k] = 1; f[k + 1] = b; } else if (b) { f[k] = 2; f[k + 1] = b.pressed ? 1 : 0; } });
  return f;
};
// A random event script through both, sample by sample.
function fuzz(js, glue) {
  let a = 12345, n = 0;
  const r = () => { a = (Math.imul(a, 1664525) + 1013904223) >>> 0; return a / 4294967296; };
  const pick = (l) => l[Math.floor(r() * l.length)];
  const keys = ["w", "W", "a", "s", "d", " ", "space", "Spacebar", "Shift", "ShiftRight", "KeyW", "ArrowUp", "up", "left", "Meta", "ControlLeft", "AltGraph", "x", "", { code: "KeyD" }, { key: "s" }, { code: "KeyQ", key: "w" }, { key: "Meta", code: "KeyW" }, { code: "KeyW", ctrlKey: true }, { key: "a", altKey: true }, { code: "Space", metaKey: true }, {}, null];
  for (let round = 0; round < 40; round += 1) {
    const o = [{}, { invertY: true, deadzone: 0.3 }, { start: "player", idle: 0.05, maxMouse: 10 }, { idle: Infinity, touchSensitivity: 0.01 }][round % 4];
    const A = js.createInput(o), B = glue.createInput(o);
    for (let i = 0; i < 300; i += 1) {
      const kind = Math.floor(r() * 9), f = (M) => (r() - 0.5) * M;
      const both = (fn) => { const p = fn(A), q = fn(B); if (JSON.stringify(p) !== JSON.stringify(q) || !Object.is(p, q) && typeof p !== "object") throw new Error(`input differs at ${round}/${i}: ${JSON.stringify(p)} / ${JSON.stringify(q)}`); };
      if (kind <= 2) { const k = pick(keys), down = r() < 0.6; both((x) => x.key(k, down)); }
      else if (kind === 3) { const dx = f(600), dy = f(600); both((x) => x.look(dx, dy)); }
      else if (kind === 4) { const dx = f(30), dy = f(30); both((x) => x.touchLook(dx, dy)); }
      else if (kind === 5) { const dx = f(2), dy = f(2); both((x) => x.stick(dx, dy)); }
      else if (kind === 6) { const p = pick([null, undefined, PAD, { axes: [0.1] }, { buttons: [true, 0.6] }, {}, { axes: [r(), r(), r(), r()], buttons: [r(), 0, 0, 0, 0, r()] }]); both((x) => x.pad(p)); }
      else if (kind === 7 && r() < 0.5) both((x) => x.tap());
      const dt = 1 / 120, yaw = f(8);
      both((x) => { const s = x.sample(dt, yaw); return [s, Object.is(s.move[0], -0), Object.is(s.axes[1], -0), x.driver, x.player, x.arbiter.idleFor]; });
      n += 1;
    }
  }
  return n;
}
export default {
  id: "keel/input",
  suites: ["input"],
  kernels: [
    {
      name: "codeOf",
      workload: "one key name to its code",
      make(js, glue, kp) {
        const [at, n] = kp.text("w");
        return { runJs: () => js.codeOf("w"), runWasm: () => glue.codeOf("w"), inner: (m) => kp.x.kp_code_repeat(m, at, n) };
      },
    },
    {
      name: "sample",
      workload: "one key, a mouse move, a pad of 4 axes and 11 buttons, then one sample",
      make(js, glue, kp) {
        const A = js.createInput(), B = glue.createInput();
        const step = (i) => { i.key("w", true); i.look(3, -2); i.pad(PAD); return i.sample(1 / 120, 0.7); };
        const f = padBytes(), at = kp.put(f);
        kp.x.kp_sample_prepare(at, 4, PAD.buttons.length, 1 / 120, 0.7);
        kp.x.kp_free(at);
        return { runJs: () => step(A), runWasm: () => step(B), inner: (m) => kp.x.kp_sample_repeat(m), check: () => fuzz(js, glue) };
      },
    },
  ],
};
