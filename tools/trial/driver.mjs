// A driver with a mind, on a real spline loop, in traffic: one frame's drive, and one mistake roll. check() runs seeded drives over open and closed routes.
import { pathThrough, straight } from "../../packages/road/src/index.ts";
import { DEFAULT_SPEC } from "../../packages/vehicle/src/index.ts";

const rng = (seed) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
const bits = new BigUint64Array(1), f64 = new Float64Array(bits.buffer);
const seal = (v) => JSON.stringify(v, (_, x) => { if (typeof x === "number") { f64[0] = x; return bits[0].toString(16); } return x; });
const outcome = (f) => { try { return f(); } catch (e) { return `threw ${e.constructor.name}: ${e.message}`; } };
const loop = (n, r, closed) => {
  const px = [], pz = [];
  for (let i = 0; i < n; i += 1) { const a = (i / n) * Math.PI * 2, d = 200 + r() * 150; px.push(Math.cos(a) * d); pz.push(Math.sin(a) * d); }
  return pathThrough(px, pz, { closed });
};
const SKILLS = { cornering: 0.6, braking: 0.5, weaving: 0.4, control: 0.45, aggression: 0.75, nerve: 0.3 };

export default {
  id: "keel/driver",
  suites: [],
  port: true,
  kernels: [{
    name: "drive",
    workload: "one frame, with a mind, three cars of traffic, on a spline loop",
    make(js, glue, kp) {
      const route = loop(12, rng(5), true);
      const me = { x: 200, z: 10, yaw: 0.3, speed: 38, yawRate: 0.1, spec: DEFAULT_SPEC };
      const traits = { skill: 0.92, line: 0.1, look: 1 }, traffic = [{ gap: 6, d: 0.5 }, { gap: -4, d: -1 }, { gap: 30, d: 2 }];
      const o = { half: 6, arcade: 0.6, mind: { seed: 77, skills: SKILLS, rate: 1.5, mistakes: js.generateDriver(77).mistakes, size: 1.2 } };
      let ready = false;
      return {
        runJs: () => js.drive(me, route, 300.5, traits, traffic, o),
        runWasm: () => glue.drive(me, route, 300.5, traits, traffic, o),
        inner(m) {
          if (!ready) { glue.drive.hold(me, route, 300.5, traits, traffic, o); ready = true; }
          return kp.x.kp_drive_repeat(m);
        },
        check() {
          const r = rng(61);
          let n = 0;
          const routes = [loop(8, r, true), loop(10, r, false), straight(0, 0, 300, 40), straight(0, 0, 1, 0)];
          const edge = (v) => { const u = r(); return u < 0.06 ? 0 : u < 0.1 ? -0 : u < 0.14 ? -v : v; };
          for (let i = 0; i < 1500; i += 1) {
            const route = routes[i % routes.length], seed = Math.floor(r() * 4294967296);
            const spec = i % 5 === 0 ? { ...DEFAULT_SPEC, steerFade: 40, grip: 0.7 } : DEFAULT_SPEC;
            const me2 = { x: edge((r() - 0.5) * 800), z: edge((r() - 0.5) * 800), yaw: edge((r() - 0.5) * 7), speed: edge(r() * 90), yawRate: edge(r() - 0.5), spec };
            const s = i % 17 === 0 ? -r() * 900 : i % 19 === 0 ? 1e7 + r() : r() * 1400;
            const tr = Array.from({ length: Math.floor(r() * 6) }, () => ({ gap: (r() - 0.5) * 40, d: (r() - 0.5) * 8 }));
            const opts = { half: 3 + r() * 6 };
            if (r() < 0.3) opts.surface = r();
            if (r() < 0.3) opts.cruise = r() * 90;
            if (r() < 0.5) opts.arcade = r() < 0.2 ? 0.7 : r() * 1.2;
            if (r() < 0.8) { const g = js.generateDriver(seed, ["hyper", "muscle", "kei", ""][i % 4]); opts.mind = { seed: g.seed, skills: g.skills, rate: 1 + r() * 8, ...(r() < 0.7 ? { mistakes: g.mistakes } : {}), ...(r() < 0.5 ? { size: g.size } : {}) }; }
            const t2 = { skill: 0.8 + r() * 0.2, line: (r() - 0.5) * 2, look: 0.5 + r() };
            const a = seal(outcome(() => js.drive(me2, route, s, t2, tr, opts))), b = seal(outcome(() => glue.drive(me2, route, s, t2, tr, opts)));
            if (a !== b) throw new Error(`drive differs at ${i}\n${a}\n${b}`);
            n += 1;
          }
          const m0 = { x: 0, z: 0, yaw: 0, speed: 20, yawRate: 0, spec: DEFAULT_SPEC }, t0 = { skill: 1, line: 0, look: 1 };
          const cases = [[m0, routes[0], NaN, t0, [], { half: 4 }], [m0, routes[0], Infinity, t0, [], { half: 4 }], [{ ...m0, speed: NaN }, routes[0], 5, t0, [], { half: 4 }], [{ ...m0, speed: 1e300 }, routes[0], 5, t0, [], { half: 4 }], [{ ...m0, x: NaN }, routes[1], 5, t0, [{ gap: NaN, d: NaN }], { half: 4 }], [m0, routes[1], 5, t0, [{ gap: 5, d: NaN }], { half: 4 }],
            [m0, { ...routes[0], x: Array.from(routes[0].x) }, 5, t0, [], { half: 4 }], [m0, routes[0], 5, t0, [], { half: 4, mind: { seed: 1 } }], [m0, routes[0], 5, t0, [], { half: 4, mind: { seed: 1, skills: SKILLS, mistakes: { all: 1 } } }], [m0, routes[0], 5, t0, Array(300).fill({ gap: 3, d: 0 }), { half: 4 }]];
          for (const c of cases) {
            const a = seal(outcome(() => js.drive(...c))), b = seal(outcome(() => glue.drive(...c)));
            if (a !== b) throw new Error(`a hand-back drive differs\n${a}\n${b}`);
            n += 1;
          }
          return n;
        },
      };
    },
  }, {
    name: "mistakeAt",
    workload: "one roll, on a corner at speed",
    make(js, glue, kp) {
      let ready = false;
      return {
        runJs: () => js.mistakeAt(9, 41, SKILLS, 0.02, 40, 0.5),
        runWasm: () => glue.mistakeAt(9, 41, SKILLS, 0.02, 40, 0.5),
        inner(m) {
          if (!ready) { glue.mistakeAt.hold(SKILLS, 0.02, 40); ready = true; }
          return kp.x.kp_mistake_repeat(m);
        },
        check() {
          const r = rng(67);
          let n = 0, some = 0;
          const one = (...args) => {
            const a = outcome(() => js.mistakeAt(...args)), b = outcome(() => glue.mistakeAt(...args));
            if (seal(a) !== seal(b)) throw new Error(`mistakeAt differs on ${seal(args)}\n${seal(a)}\n${seal(b)}`);
            n += 1;
            if (a) some += 1;
          };
          const sk = () => ({ cornering: r(), braking: r(), weaving: r(), control: r(), aggression: r(), nerve: r() });
          for (let i = 0; i < 4000; i += 1) {
            const seed = i % 9 === 0 ? 0 : i % 9 === 1 ? 4294967295 : i % 9 === 2 ? -5 : i % 9 === 3 ? 1.5 : Math.floor(r() * 4294967296);
            const nn = i % 7 === 0 ? 0 : i % 7 === 1 ? -3 : i % 7 === 2 ? 2 ** 40 + 7 : Math.floor(r() * 2000);
            const scale = i % 3 === 0 ? { overcook: r() * 2, lateBrake: r() * 2, lift: r() * 2, twitch: r() * 2, dive: r() * 2 } : undefined;
            one(seed, nn, sk(), r() * 0.1, r() * 60, i % 2 ? r() : 0, 1 + r() * 20, scale, i % 5 === 0 ? 1 : r() * 3);
          }
          for (const c of [[1, NaN, SKILLS, 0.1, 40], [1, 1.5, SKILLS, 0.1, 40], [1, 2 ** 60, SKILLS, 0.1, 40], [1, Infinity, SKILLS, 0.1, 40], [1, 1, SKILLS, NaN, NaN], [1, 1, SKILLS, 0.1, 40, 0, 1, { all: 1 }], [NaN, 1, SKILLS, 0.1, 40], [1, 1, { cornering: 0.5 }, 0.1, 40], [1, 1, SKILLS, 0.1, 40, 0, 1e9, undefined, NaN]]) one(...c);
          if (some === 0) throw new Error("no roll made a mistake, so nothing was compared");
          return n;
        },
      };
    },
  }],
};
