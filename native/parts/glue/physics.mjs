// keel/physics: createCharacter and boxDistance over the part. A body's state stays plain fields, as the TypeScript's, so a game can read and set
// them; each step copies them in and back. The world is copied once, when the body is made: a box moved afterwards isn't seen.
const TUNING_KEYS = ["radius", "gravity", "runSpeed", "runAccel", "friction", "airAccel", "jump", "coyote", "buffer", "wallMin", "wallGravity", "wallTime", "wallKick", "wallUp", "railSnap", "railLift", "railPush", "railCruise", "railMax", "skimMin", "skimDrag", "respawn", "slopeMax", "maxFall", "stepDown"];

export const overrides = (kp, js) => {
  const x = kp.x;
  const gone = new FinalizationRegistry((id) => x.kp_body_free(id));
  const at = x.kp_body_shared();
  let shared = null;
  const share = () => { if (shared === null || shared.buffer !== x.memory.buffer) shared = new Float64Array(x.memory.buffer, at, 37); return shared; };
  const solids = (list) => {
    const flat = new Float64Array(list.length * 9);
    list.forEach((b, i) => flat.set([b.c[0], b.c[1], b.c[2], b.h[0], b.h[1], b.h[2], b.yaw ?? 0, b.lo ?? 0, b.kind === "wedge" ? 1 : 0], i * 9));
    return flat;
  };
  const put3 = (s, i, v) => { s[i] = v[0]; s[i + 1] = v[1]; s[i + 2] = v[2]; };
  const maybe = (s, i, v) => { s[i] = v ? 1 : 0; if (v) put3(s, i + 1, v); };
  const got = (s, i) => (s[i] !== 0 ? [s[i + 1], s[i + 2], s[i + 3]] : null);
  const three = (s, i) => [s[i], s[i + 1], s[i + 2]];
  const load = (s, b, modes) => {
    put3(s, 0, b.pos); put3(s, 3, b.vel);
    s[6] = modes.indexOf(b.mode);
    s[7] = b.facing; s[8] = b.time; s[9] = b.wallTime; s[10] = b.railS; s[11] = b.railDir;
    s[12] = b.coyote; s[13] = b.buffer; s[14] = b.sinking; s[15] = b.rail ?? -1;
    put3(s, 16, b.checkpoint);
    maybe(s, 19, b.wall); maybe(s, 23, b.wallFace); maybe(s, 27, b.slope);
  };
  const save = (s, b, modes) => {
    b.pos = three(s, 0); b.vel = three(s, 3);
    b.mode = modes[s[6]];
    b.facing = s[7]; b.time = s[8]; b.wallTime = s[9]; b.railS = s[10]; b.railDir = s[11];
    b.coyote = s[12]; b.buffer = s[13]; b.sinking = s[14]; b.rail = s[15] < 0 ? null : s[15];
    b.checkpoint = three(s, 16);
    b.wall = got(s, 19); b.wallFace = got(s, 23); b.slope = got(s, 27);
  };
  const eventsOf = (b, count) => {
    b.events.length = 0;
    if (count === 0) return;
    const e = kp.out(Float64Array), names = js.BODY_EVENTS;
    for (let i = 0; i < count; i += 1) {
      const o = i * 8, type = names[e[o]], item = { type, at: [e[o + 1], e[o + 2], e[o + 3]] };
      const dir = [e[o + 5], e[o + 6], e[o + 7]];
      if (type === "landed") item.speed = e[o + 4];
      else if (type === "wallStart" || type === "wallRunning" || type === "wallJump") item.n = dir;
      else if (type === "grinding") item.tan = dir;
      b.events.push(item);
    }
  };
  return {
    boxDistance(p, b) {
      const d = x.kp_box_distance(p[0], p[1], p[2], b.c[0], b.c[1], b.c[2], b.h[0], b.h[1], b.h[2], b.yaw ?? 0), s = share();
      return { d, n: [s[0], s[1], s[2]] };
    },

    createCharacter(spec) {
      const { boxes = [], wedges = [], rails = [], waterY = 0, spawn = [0, 1, 0], tuning = {} } = spec;
      const K = { ...js.TUNING, ...tuning }, numbers = TUNING_KEYS.map((k) => K[k]);
      if (!numbers.every((v) => typeof v === "number")) return js.createCharacter(spec);
      const bAt = kp.put(solids(boxes)), wAt = kp.put(solids(wedges));
      const cAt = kp.put(new Int32Array(rails.map((r) => r.length))), rAt = kp.put(new Float64Array(rails.flatMap((r) => r.flatMap((v) => [v[0], v[1], v[2]]))));
      const tAt = kp.put(new Float64Array(numbers));
      const id = x.kp_body_new(bAt, boxes.length, wAt, wedges.length, cAt, rails.length, rAt, waterY, spawn[0], spawn[1], spawn[2], tAt);
      for (const a of [bAt, wAt, cAt, rAt, tAt]) x.kp_free(a);
      const modes = js.BODY_MODES;
      const body = {
        pos: [spawn[0], spawn[1], spawn[2]], vel: [0, 0, 0], mode: "air", facing: 0, time: 0,
        wall: null, wallFace: null, wallTime: 0, rail: null, railS: 0, railDir: 1, coyote: 0, buffer: 0, sinking: 0,
        checkpoint: [spawn[0], spawn[1], spawn[2]], events: [], slope: null,
        step(dt, input) {
          const s = share(), move = input.move ?? [0, 0];
          load(s, body, modes);
          s[31] = dt; s[32] = move[0]; s[33] = move[1]; s[34] = input.jump ? 1 : 0; s[35] = input.hold ? 1 : 0;
          kp.check(x.kp_body_step(id));
          const after = share();
          save(after, body, modes);
          eventsOf(body, after[36]);
          return body;
        },
      };
      gone.register(body, id);
      return body;
    },
  };
};
