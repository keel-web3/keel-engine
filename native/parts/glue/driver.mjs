// keel/driver: drive and mistakeAt over the part. A route is copied in once per Path, because copying it on every call would cost more than the drive: a Path's arrays
// must not change after the first drive. Odd numbers, a partial mistakes table and a route that isn't a Path's four Float64Arrays stay in JavaScript.
const KINDS = ["overcook", "lateBrake", "lift", "twitch", "dive"];

export const overrides = (kp, js) => {
  const x = kp.x, ARGS = x.kp_drive_args(), MAX_TRAFFIC = x.kp_drive_traffic();
  const routes = new WeakMap();
  const gone = new FinalizationRegistry((id) => x.kp_route_free(id));
  let io = null;
  const view = () => {
    if (!io || io.buffer !== x.memory.buffer) io = new Float64Array(x.memory.buffer, x.kp_drive_io(), ARGS + MAX_TRAFFIC * 2 + 8);
    return io;
  };
  const isPath = (p) => p.x instanceof Float64Array && p.z instanceof Float64Array && p.yaw instanceof Float64Array && p.curve instanceof Float64Array
    && p.length >= 1 && p.x.length === p.length && p.z.length === p.length && p.yaw.length === p.length && p.curve.length === p.length;
  const routeOf = (p) => {
    let id = routes.get(p);
    if (id !== undefined) return id;
    const L = p.length, at = x.kp_alloc(L * 32), all = new Float64Array(x.memory.buffer, at, L * 4);
    all.set(p.x, 0); all.set(p.z, L); all.set(p.yaw, 2 * L); all.set(p.curve, 3 * L);
    id = x.kp_route_add(at, L, p.closed ? 1 : 0);
    x.kp_free(at);
    routes.set(p, id);
    gone.register(p, id);
    return id;
  };
  const plain = (v, most) => typeof v === "number" && v > -most && v < most;
  const skillsFit = (k) => plain(k.cornering, 1e9) && plain(k.braking, 1e9) && plain(k.weaving, 1e9) && plain(k.control, 1e9) && plain(k.aggression, 1e9) && plain(k.nerve, 1e9);
  const scaleFits = (m) => KINDS.every((k) => typeof m[k] === "number");
  const canDrive = (me, route, s, traits, traffic, o) => {
    const spec = me.spec, mind = o.mind;
    if (!Array.isArray(traffic) || traffic.length > MAX_TRAFFIC || !isPath(route)) return false;
    if (!plain(s, 1e12) || !plain(me.speed, 1e9) || !plain(traits.look, 1e6) || !plain(traits.line, 1e9) || !plain(traits.skill, 1e9) || !plain(o.half, 1e9)) return false;
    if (!(typeof me.x === "number" && typeof me.z === "number" && typeof me.yaw === "number" && typeof me.yawRate === "number")) return false;
    if (typeof spec.steerLock !== "number" || typeof spec.grip !== "number") return false;
    if (mind) {
      if (!mind.skills || !skillsFit(mind.skills) || typeof mind.seed !== "number") return false;
      if (mind.mistakes && !scaleFits(mind.mistakes)) return false;
    }
    return true;
  };
  const writeArgs = (b, me, s, traits, traffic, o) => {
    const spec = me.spec, mind = o.mind;
    let i = 0;
    b[i++] = me.x; b[i++] = me.z; b[i++] = me.yaw; b[i++] = me.speed; b[i++] = me.yawRate;
    b[i++] = spec.frontAxle; b[i++] = spec.rearAxle; b[i++] = spec.grip; b[i++] = spec.steerLock; b[i++] = spec.steerFade ?? 70; b[i++] = spec.peakAngle;
    b[i++] = s; b[i++] = traits.skill; b[i++] = traits.line; b[i++] = traits.look; b[i++] = o.half; b[i++] = o.surface ?? 1; b[i++] = o.cruise ?? 200; b[i++] = o.arcade ?? 0;
    b[i++] = mind ? 1 : 0;
    if (mind) {
      const k = mind.skills, m = mind.mistakes;
      b[i++] = mind.seed >>> 0; b[i++] = mind.rate ?? 1; b[i++] = m ? 1 : 0; b[i++] = mind.size ?? 1;
      b[i++] = k.cornering; b[i++] = k.braking; b[i++] = k.weaving; b[i++] = k.control; b[i++] = k.aggression; b[i++] = k.nerve;
      if (m) { b[i++] = m.overcook; b[i++] = m.lateBrake; b[i++] = m.lift; b[i++] = m.twitch; b[i++] = m.dive; } else i += 5;
    } else i += 15;
    b[i++] = traffic.length;
    for (let t = 0, at = ARGS; t < traffic.length; t += 1) { b[at++] = traffic[t].gap; b[at++] = traffic[t].d; }
  };
  function drive(me, route, s, traits, traffic, o) {
    if (!canDrive(me, route, s, traits, traffic, o)) return js.drive(me, route, s, traits, traffic, o);
    const id = routeOf(route), b = view();
    writeArgs(b, me, s, traits, traffic, o);
    x.kp_drive(id);
    return { throttle: b[0], brake: b[1], steer: b[2] };
  }
  /** For the trial: holds these arguments in the part, so the repeat entry drives with nothing crossing. */
  drive.hold = (me, route, s, traits, traffic, o) => { const id = routeOf(route); writeArgs(view(), me, s, traits, traffic, o); x.kp_drive_prepare(id); };
  function mistakeAt(seed, n, sk, bend, speed, pressure = 0, rate = 1, scale, bigger = 1) {
    if (!Number.isSafeInteger(n) || !skillsFit(sk) || typeof bend !== "number" || typeof speed !== "number" || typeof pressure !== "number" || typeof rate !== "number" || typeof bigger !== "number" || typeof seed !== "number" || (scale && !scaleFits(scale))) return js.mistakeAt(seed, n, sk, bend, speed, pressure, rate, scale, bigger);
    const b = view();
    b[0] = sk.cornering; b[1] = sk.braking; b[2] = sk.weaving; b[3] = sk.control; b[4] = sk.aggression; b[5] = sk.nerve;
    if (scale) { b[6] = scale.overcook; b[7] = scale.lateBrake; b[8] = scale.lift; b[9] = scale.twitch; b[10] = scale.dive; }
    x.kp_mistake_at(seed >>> 0, n, bend, speed, pressure, rate, scale ? 1 : 0, bigger);
    return b[0] < 0 ? null : { kind: KINDS[b[0]], size: b[1], side: b[2] };
  }
  mistakeAt.hold = (sk, bend, speed) => { const b = view(); b[0] = sk.cornering; b[1] = sk.braking; b[2] = sk.weaving; b[3] = sk.control; b[4] = sk.aggression; b[5] = sk.nerve; x.kp_mistake_prepare(bend, speed); };
  return { drive, mistakeAt };
};
