// keel/input: sample and the rest of the device calls over the part, and codeOf. The arbiter stays the JavaScript object, its numbers carried across with each sample.
const textOf = (kp, s) => (s === undefined ? [0, 0] : kp.text(s));
const NONE = [0, 0];

export const overrides = (kp, js) => {
  const x = kp.x;
  const names = Object.keys(js.GAME_KEYS);
  const free = typeof FinalizationRegistry === "function" ? new FinalizationRegistry((h) => x.kp_input_free(h)) : null;
  // A key as the part reads it: kind, key, code, flags. Null: not something the part can take.
  const keyOf = (k) => {
    if (typeof k === "string") return { kind: 0, key: k, code: undefined, flags: 1 };
    if (!k || typeof k !== "object") return null;
    const key = k.key ?? undefined, code = k.code ?? undefined;
    if ((key !== undefined && typeof key !== "string") || (code !== undefined && typeof code !== "string")) return null;
    return { kind: 1, key, code, flags: (key !== undefined ? 1 : 0) | (code !== undefined ? 2 : 0) | (k.metaKey ? 4 : 0) | (k.ctrlKey ? 8 : 0) | (k.altKey ? 16 : 0) };
  };
  return {
    codeOf(k) {
      const q = keyOf(k);
      if (!q) return js.codeOf(k);
      const [a, an] = textOf(kp, q.key), [b, bn] = q.code === undefined ? NONE : kp.text(q.code);
      const c = x.kp_code_of(q.kind, a, an, b, bn, q.flags);
      x.kp_free(a); if (bn) x.kp_free(b);
      return c < 0 ? null : names[c];
    },
    createInput(o = {}) {
      const input = js.createInput(o), opt = input.opt, a = input.arbiter;
      for (const n of ["sensitivity", "lookSpeed", "deadzone", "idle", "touchSensitivity", "touchRadius", "maxMouse"]) if (typeof opt[n] !== "number") return input;
      const h = x.kp_input_new(opt.sensitivity, opt.invertY ? 1 : 0, opt.lookSpeed, opt.deadzone, opt.idle, opt.start === "player" ? 1 : 0, opt.touchSensitivity, opt.touchRadius, opt.maxMouse);
      free?.register(input, h);
      let pad = null;
      input.key = (k, down) => {
        const q = keyOf(k);
        if (!q) {
          // (Not a string or a plain event: as text, the way the TypeScript reads it.)
          const s = String(k && typeof k === "object" ? "" : k);
          const [t, n] = kp.text(s), r = x.kp_input_key(h, 0, t, n, 0, 0, 1, down ? 1 : 0);
          x.kp_free(t);
          return r === 1;
        }
        const [t, n] = textOf(kp, q.key), [b, bn] = q.code === undefined ? NONE : kp.text(q.code);
        const r = x.kp_input_key(h, q.kind, t, n, b, bn, q.flags, down ? 1 : 0);
        x.kp_free(t); if (bn) x.kp_free(b);
        return r === 1;
      };
      input.look = (dx, dy) => x.kp_input_look(h, dx, dy);
      input.touchLook = (dx, dy) => x.kp_input_touch(h, dx, dy);
      input.stick = (sx, sy) => x.kp_input_stick(h, sx, sy);
      input.tap = () => x.kp_input_tap(h);
      input.blur = () => x.kp_input_blur(h);
      input.pad = (p) => { pad = p ?? null; };
      input.sample = (dt, viewYaw = 0) => {
        if (input.pollPads) pad = input.pollPads() ?? null;
        let at = 0, axes = -1, buttons = 0;
        if (pad) {
          const ax = pad.axes ?? [], b = pad.buttons ?? [];
          axes = ax.length; buttons = b.length;
          const f = new Float64Array(axes + buttons * 2);
          for (let i = 0; i < axes; i += 1) f[i] = ax[i] ?? 0;
          for (let i = 0; i < buttons; i += 1) {
            const v = b[i], k = axes + i * 2;
            if (typeof v === "number") { f[k] = 1; f[k + 1] = v; }
            else if (v === null || v === undefined) f[k] = 0;
            else { f[k] = 2; f[k + 1] = v.pressed ? 1 : 0; }
          }
          at = kp.put(f);
        }
        const r = x.kp_input_sample(h, dt, viewYaw, a.driver === "player" ? 1 : 0, a.idleFor, a.idle, at, axes, buttons);
        const q = new Float64Array(x.memory.buffer, r, 11);
        const driver = q[9] ? "player" : "autopilot";
        a.driver = driver; a.idleFor = q[10];
        const out = { move: [q[0], q[1]], axes: [q[2], q[3]], look: [q[4], q[5]], jump: q[6] !== 0, hold: q[7] !== 0, sprint: q[8] !== 0, driver, player: driver === "player" };
        if (at) x.kp_free(at);
        return out;
      };
      return input;
    },
  };
};
