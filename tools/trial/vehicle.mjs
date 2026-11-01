// A car on flat ground. No shared suite holds this port, so check() compares the whole state after every step of many seeded drives.
const FRAMES = 60;
const script = (f) => ({ throttle: 1, brake: 0, steer: (f % 20) / 20 - 0.5, handbrake: 0, traction: 1, stability: 0.5, arcade: 0.6 });
const bits = new BigUint64Array(1), f64 = new Float64Array(bits.buffer);
const seal = (v) => JSON.stringify(v, (_, x) => { if (typeof x === "number") { f64[0] = x; return bits[0].toString(16); } return x === undefined ? "undefined" : x; });
const rng = (seed) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
const state = (car) => { const { spec, ...rest } = car; return rest; };

function specs(js, r) {
  const base = js.DEFAULT_SPEC;
  const kinds = ["rwd", "fwd", "awd"];
  const spec = { ...base, mass: 700 + r() * 2000, grip: 0.6 + r() * 0.8, drivetrain: kinds[Math.floor(r() * 3)], abs: r() < 0.7, diffLock: r(), height: 1 + r() * 1.2 };
  if (r() < 0.3) spec.bodyContacts = Array.from({ length: 4 + Math.floor(r() * 8) }, () => [r() - 0.5, r() - 0.5, r() * 4 - 2]);
  if (r() < 0.3) spec.crushBelt = r();
  if (r() < 0.3) spec.loadSens = r() * 0.3;
  if (r() < 0.3) spec.steerFade = 30 + r() * 60;
  if (r() < 0.3) spec.wheelWidth = 0.15 + r() * 0.2;
  return spec;
}
function inputOf(r) {
  const edge = (v) => { const u = r(); return u < 0.1 ? 0 : u < 0.15 ? 1 : u < 0.2 ? -1 : v; };
  const input = { throttle: edge(r()), brake: r() < 0.5 ? 0 : edge(r()), steer: edge(r() * 2 - 1), handbrake: r() < 0.7 ? 0 : r() };
  if (r() < 0.3) input.traction = r();
  if (r() < 0.3) input.stability = r() < 0.2 ? 1 : r();
  if (r() < 0.4) input.arcade = r() < 0.1 ? 0.7 : r();
  if (r() < 0.1) input.arcade = 1.5;
  if (r() < 0.2) input.boost = r() < 0.2 ? -0.5 : r();
  if (r() < 0.1) input.hold = true;
  if (r() < 0.1) input.fullSteering = true;
  if (r() < 0.2) { input.manual = true; input.shift = [-1, 0, 1][Math.floor(r() * 3)]; }
  return input;
}

export default {
  id: "keel/vehicle",
  suites: [],
  port: true,
  kernels: [{
    name: "stepVehicle",
    workload: `${FRAMES} steps of the default coupe on FLAT, arcade 0.6`,
    make(js, glue, kp) {
      const drive = (f) => {
        const car = js.createVehicle(js.DEFAULT_SPEC, 0, 0, 0);
        for (let i = 0; i < FRAMES; i += 1) f.stepVehicle(car, script(i), 1 / 60);
        return state(car);
      };
      let ready = false;
      return {
        runJs: () => drive(js),
        runWasm: () => drive(glue),
        inner(m) {
          if (!ready) { glue.stepVehicle.hold(js.createVehicle(js.DEFAULT_SPEC, 0, 0, 0), 1 / 60, FRAMES); ready = true; }
          return kp.x.kp_vehicle_repeat(m);
        },
        check() {
          let n = 0;
          for (let seed = 1; seed <= 260; seed += 1) {
            const r = rng(seed * 2654435761);
            const spec = specs(js, r);
            const yaw = r() < 0.2 ? 0 : (r() - 0.5) * 7, x = (r() - 0.5) * 2000, z = (r() - 0.5) * 2000;
            const a = js.createVehicle(spec, x, z, yaw), b = js.createVehicle(spec, x, z, yaw);
            const pose = r();
            for (const c of [a, b]) {
              // Rolled onto its side, its roof, in the air, or moving already, so the body contacts run.
              if (pose < 0.25) c.q = [Math.SQRT1_2, 0, 0, Math.SQRT1_2];
              else if (pose < 0.45) c.q = [0, 0, 1, 0];
              else if (pose < 0.55) c.p[1] += 3;
              if (pose > 0.5) { c.v[2] = 40 * pose; c.w[1] = pose - 0.7; }
            }
            let input = inputOf(r);
            for (let f = 0; f < 40; f += 1) {
              if (f % 10 === 0) input = inputOf(r);
              js.stepVehicle(a, input, 1 / 60);
              glue.stepVehicle(b, input, 1 / 60);
              if (seal(state(a)) !== seal(state(b))) throw new Error(`stepVehicle differs: seed ${seed} frame ${f}\n${seal(state(a))}\n${seal(state(b))}`);
              n += 1;
            }
          }
          // Burnouts from a standstill: both pedals, the handbrake, and staged on the line, on every drivetrain.
          for (const drivetrain of ["rwd", "fwd", "awd"]) {
            for (const input of [{ throttle: 1, brake: 1, steer: 0.7, handbrake: 0 }, { throttle: 1, brake: 0, steer: -0.4, handbrake: 1 }, { throttle: 1, brake: 0, steer: 0, handbrake: 0, hold: true }]) {
              const spec = { ...js.DEFAULT_SPEC, drivetrain }, a = js.createVehicle(spec, 0, 0, 0), b = js.createVehicle(spec, 0, 0, 0);
              for (let f = 0; f < 120; f += 1) {
                js.stepVehicle(a, input, 1 / 60);
                glue.stepVehicle(b, input, 1 / 60);
                if (seal(state(a)) !== seal(state(b))) throw new Error(`a burnout differs: ${drivetrain} frame ${f}`);
                n += 1;
              }
            }
          }
          return n;
        },
      };
    },
  }],
};
