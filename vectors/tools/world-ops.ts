// The TypeScript side of packages/world: what native/keel/test/vectors/world_ops.cpp is held to.

import { appendFileSync } from "node:fs";
import { dcos, dsin } from "../../packages/core/src/index.ts";
import { WORLD_SNAPSHOT } from "../../packages/codec/src/schemas/world.ts";
import { encode } from "../../packages/codec/src/runtime.ts";
import { entityOf } from "../../packages/entity/src/index.ts";
import { defineObject, worldColliders, worldRails } from "../../packages/object/src/index.ts";
import type { ObjectInstance, ObjectSpec } from "../../packages/object/src/index.ts";
import { createWorld } from "../../packages/world/src/index.ts";
import type { Frame, Gen, World, WorldEntity } from "../../packages/world/src/index.ts";
import { GLOBAL_SCOPES, createSettings, formatLocks, isEntry, isScope, layers, namedStream, parseLocks, resolveRules, targetRules, worldSeed, ENGINE_DEFAULTS, RULE_KEYS } from "../../packages/world/src/index.ts";
import type { Config, LockText, Settings, SettingValue } from "../../packages/world/src/index.ts";
import { rampBudget, rampIndicesForTarget } from "../../packages/core/src/index.ts";
import { canonicalJson } from "../../packages/replay/src/run.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

const plain = (v: unknown): unknown => (v === undefined ? "<undefined>" : JSON.parse(JSON.stringify(v)));
type Cmd = [string, ...unknown[]];
const thingOf = (t: unknown): string | { id: string; tags: string[] } | null => t as never;

function runCommand(set: Settings, c: Cmd): unknown {
  const [op, a, b, v, o, th] = c;
  const thing = thingOf(th ?? null);
  try {
    switch (op) {
      case "set": return set.set(a as string, b as string, v as SettingValue, (o ?? {}) as object, thing);
      case "lock": return set.lock(a as string, b as string, (v ?? undefined) as SettingValue | undefined, (o ?? {}) as object, thing);
      case "unlock": return set.unlock(a as string, b as string);
      case "unset": return set.unset(a as string, b as string, (o ?? {}) as object);
      case "propose": return { value: set.propose(a as string, b as SettingValue, thingOf(v ?? null)) };
      case "clearSeed": set.clearSeed(); return {};
      case "get": return { value: set.get(a as string, thingOf(b ?? null), (v ?? undefined) as SettingValue | undefined) };
      case "has": return [set.has(a as string, thingOf(b ?? null)), set.locked(a as string, thingOf(b ?? null))];
      case "section": return set.section(a as string, thingOf(b ?? null));
      case "resolved": return set.resolved(thingOf(a ?? null));
      case "explain": return set.explain(a as string, thingOf(b ?? null));
      case "scope": return set.scope(a as string);
      case "json": return set.toJSON();
      default: throw new Error(`no command ${op}`);
    }
  } catch (e) { return { threw: (e as Error).message }; }
}
const TAGS: Record<string, string[]> = { "bench-1": ["seat", "wood"], "cat-1": ["animal"], "bär": ["animal", "animal", "Z", "a"] };

export const WORLD_OPS: Record<string, Op> = {
  "world.scopes": ([list]) => (JSON.parse(sOf(list!)) as string[]).map((n) => u(isScope(n) ? 1 : 0)),
  "world.entries": ([list]) => (JSON.parse(sOf(list!)) as unknown[]).map((n) => u(isEntry(n) ? 1 : 0)),
  "world.config": ([names, script]) => {
    let cfg: Config;
    try { cfg = layers((JSON.parse(sOf(names!)) as string[]).map((name) => ({ name, values: {} }))); } catch (e) { return [s(`threw: ${(e as Error).message}`)]; }
    const out: unknown[] = [];
    for (const [op, a, b, v, o] of JSON.parse(sOf(script!)) as Cmd[]) {
      try {
        if (op === "set") out.push(cfg.set(a as string, b as string, v as SettingValue, (o ?? {}) as object));
        else if (op === "lock") out.push(cfg.lock(a as string, b as string, (v ?? undefined) as SettingValue | undefined, (o ?? {}) as object));
        else if (op === "unlock") out.push(cfg.unlock(a as string, b as string));
        else if (op === "unset") out.push(cfg.unset(a as string, b as string, (o ?? {}) as object));
        else if (op === "explain") out.push(cfg.explain(a as string));
        else out.push(cfg.resolved());
      } catch (e) { out.push({ threw: (e as Error).message }); }
    }
    out.push(cfg.refusals, cfg.keys(), cfg.names, cfg.toJSON());
    return [s(canonicalJson(plain(out)))];
  },
  "world.settings": ([start, script, _reloadAt]) => {
    const set = createSettings({ ...(JSON.parse(sOf(start!)) as object), tagsOf: (id) => TAGS[id] }), out: unknown[] = [];
    for (const c of JSON.parse(sOf(script!)) as Cmd[]) out.push(plain(runCommand(set, c)) ?? null);
    return [sha(new TextEncoder().encode(canonicalJson(out))), s(canonicalJson(plain(set.toJSON())))];
  },
  "world.locks": ([text]) => {
    try {
      const l = parseLocks(sOf(text!));
      return [s(JSON.stringify(l)), s(formatLocks(l))];
    } catch (e) { return [s((e as Error).message), s("")]; }
  },
  "world.format": ([list]) => [s(formatLocks(JSON.parse(sOf(list!)) as LockText[]))],
  "world.seed": ([list]) => (JSON.parse(sOf(list!)) as string[]).map((t) => s(worldSeed(t))),
  "world.stream": ([seed, name, count, start]) => {
    const S = namedStream(sOf(seed!), sOf(name!), uOf(start!)), o: number[] = [];
    for (let i = 0, n = uOf(count!); i < n; i += 1) {
      const k = i % 6;
      if (k === 0) o.push(S.f());
      else if (k === 1) o.push(S.between(-3, 8));
      else if (k === 2) o.push(S.int(-4, 40));
      else if (k === 3) o.push(["a", "b", "c", "d", "e", "f", "g"].indexOf(S.pick(["a", "b", "c", "d", "e", "f", "g"])));
      else if (k === 4) o.push(S.chance(0.3) ? 1 : 0);
      else o.push(S.weighted([[0, 1], [1, 2.5], [2, 0.25], [3, 0]]));
    }
    return [sha(new Float64Array(o)), u(S.cursor)];
  },
  "world.defaults": () => [s(JSON.stringify(ENGINE_DEFAULTS))],
  "world.rules": ([w, h, overrides]) => {
    const t = targetRules(dOf(w!), dOf(h!)), o = JSON.parse(sOf(overrides!)) as Record<string, SettingValue>, r = resolveRules(t, (k) => o[k]);
    const nums = (x: typeof t): Tokens => [x.width, x.height, x.min, x.screen, x.steps, x.dither, x.pattern, x.fov, x.arm, x.particleSize, x.outline, x.rampLength].map(d);
    return [...nums(t), s(t.band), s(t.screenId), ...nums(r), ...Object.keys(RULE_KEYS).map((k) => s((r.from as Record<string, string>)[k]!))];
  },
  "world.ramps": ([lens]) => (JSON.parse(sOf(lens!)) as [number, number][]).map(([len, side]) => s(JSON.stringify([rampBudget(side) === Infinity ? null : rampBudget(side), rampIndicesForTarget(len, side)]))),
};

function script(seed: number, count: number): Cmd[] {
  const r = drawer(seed), out: Cmd[] = [];
  const scopes = [...GLOBAL_SCOPES, "tag:animal", "tag:seat", "tag:a", "id:bench-1", "id:cat-1", "seed:cat-1", "seed:bench-1", "id:bär", "nope"];
  const keys = ["render.palette", "render.fog", "system.physics.gravity", "species", "pins.tail", "pins.eyes", "show", "fx.glow", "mat.wood"];
  const things: unknown[] = [null, "bench-1", "cat-1", "bär", "unknown", { id: "cat-1", tags: ["seat"] }, { id: "x", tags: ["a", "animal", "a"] }];
  const values: SettingValue[] = ["dusk", 4, 0.1, true, false, null, [1, 2], { a: 1 }, { value: 3 }, "é", -0.5];
  const opts: unknown[] = [undefined, { lock: true }, { note: "why" }, { force: true }, { lock: true, note: "n" }];
  const of = <T,>(l: readonly T[]): T => l[Math.floor(r() * l.length)]!;
  for (let i = 0; i < count; i += 1) {
    const k = Math.floor(r() * 14), a = of(scopes), b = of(keys), v = of(values), o = of(opts) ?? null, th = of(things);
    if (k < 3) out.push(["set", a, b, v, o, th]);
    else if (k === 3) out.push(["lock", a, b, r() < 0.3 ? undefined : v, o, th]);
    else if (k === 4) out.push(["unlock", a, b]);
    else if (k === 5) out.push(["unset", a, b, null, o]);
    else if (k === 6) out.push(["propose", b, v, th]);
    else if (k === 7) out.push(r() < 0.1 ? ["clearSeed"] : ["json"]);
    else if (k === 8) out.push(["get", b, th, r() < 0.5 ? undefined : 9]);
    else if (k === 9) out.push(["has", b, th]);
    else if (k === 10) out.push(["section", r() < 0.5 ? "pins" : "render", th]);
    else if (k === 11) out.push(["resolved", th]);
    else if (k === 12) out.push(["explain", b, th]);
    else out.push(["scope", a]);
  }
  return out;
}
const j = (v: unknown): string => s(JSON.stringify(v));

export function worldSettingCases(line: (op: string, input: Tokens) => string): string[] {
  const out = [
    line("world.scopes", [j(["engine", "runtime", "seed", "tag:x", "id:a b", "seed:y", "tag:", "tag", "id:", "foo", "tag:a\nb", "id:a b", "seed:é", "ENGINE", " tag:x"])]),
    line("world.entries", [j([{ value: 1 }, { value: 1, lock: true, note: "x" }, { value: null }, { value: 1, extra: 2 }, { lock: true }, 3, null, [{ value: 1 }], {}])]),
    line("world.defaults", []),
  ];
  const cfgScript = [["set", "a", "k", 1], ["set", "b", "k", 2, { note: "n" }], ["explain", "k"], ["lock", "a", "k"], ["set", "b", "k", 3], ["set", "a", "k", 4], ["set", "a", "k", 5, { force: true }], ["explain", "k"], ["resolved"], ["unset", "b", "k"], ["unset", "a", "k"], ["lock", "c", "m"], ["unset", "a", "k", null, { force: true }], ["lock", "b", "z", 9, { note: "kept" }], ["unlock", "b", "z"], ["unlock", "b", "z"], ["unlock", "b", "none"], ["lock", "c", "k", 1], ["set", "nope", "k", 1], ["explain", "z"], ["set", "c", "k.a", { value: 1 }], ["set", "c", "k.b", { a: { b: [1, null] } }], ["resolved"]];
  out.push(line("world.config", [j(["a", "b", "c"]), j(cfgScript)]), line("world.config", [j(["a", "a"]), j([])]));
  const start = { project: { "render.palette": "p", show: { value: false, lock: true, note: "kept" } }, scene: { species: "cat" }, scopes: { "tag:animal": { "pins.tail": 2 }, "id:cat-1": { species: { value: "fox", lock: true } } } };
  for (const [seed, st, n] of [[50, start, 800], [51, {}, 500], [52, { engine: ENGINE_DEFAULTS }, 500]] as const)
    for (const at of [0, Math.floor(n / 2)]) out.push(line("world.settings", [j(st), j(script(seed, n)), u(at)]));
  for (const t of ["scene/render.palette=dusk;tag:animal/species=cat;id:bench-1/material=oak", "  a/b=1 ; c/d=true;; e/f=[\"fog\"];g/h={\"x\":1};i/j=~dusk;k/l=~4;m/n=;o/p=~", "a/b=c=d", "a/b/c=d", "x", "a/=1", "/b=1", "a/b", "a/b=1\n", " a/b=2﻿", "a/b=1e3;c/d=null;e/f=\"s\";g/h=01", "\n"]) out.push(line("world.locks", [s(t)]));
  out.push(line("world.format", [j([{ scope: "a", key: "b", value: "s" }, { scope: "a", key: "c", value: 1.5, lock: false }, { scope: "d", key: "e", value: { z: 1, a: [true, null, "x"] }, lock: true }, { scope: "f", key: "g", value: null, lock: false }])]));
  out.push(line("world.seed", [j(["1", "garden", "0x" + "Ab".repeat(32), "0X" + "ab".repeat(32), "0x" + "ab".repeat(31), "é"])]));
  for (const [seed, name, n, at] of [["0x" + "12".repeat(32), "x", 600, 0], ["0x" + "12".repeat(32), "rng:particles", 300, 77]] as const) out.push(line("world.stream", [s(seed), s(name), u(n), u(at)]));
  const auto = {};
  for (const [w, h] of [[32, 32], [64, 64], [128, 128], [256, 256], [48, 90], [320, 200], [24, 24], [8, 8], [96, 96], [129, 129]]) out.push(line("world.rules", [d(w!), d(h!), j(auto)]));
  out.push(line("world.rules", [d(64), d(64), j({ "render.dither.screen": 0, "render.rampLength": "full", "system.camera.fov": 0.9, "system.camera.arm": "auto", "render.outline": null, "system.particles.size": 2 })]));
  out.push(line("world.ramps", [j([[16, 24], [16, 25], [16, 32], [3, 24], [5, 24], [32, 48], [40, 64], [40, 96], [40, 128], [40, 129], [1, 8], [2, 8], [6, 24]])]));
  return out;
}

// ---------------------------------------------------------------- the runtime
//
// A scene is plain data both sides build from. `object` and `entity` aren't ported, so `sceneTable` runs the real ones here and hands C++
// what they gave as data: each object's colliders, rails and parts; each make's numbers. Animators are a stand-in on both sides (a body's
// capsules, from its position), and anim states are left out of what's compared, for the same reason.

type Vec3 = [number, number, number];
interface Scene {
  seed: string; size?: [number, number]; step?: number; config?: unknown; camera?: object; materials?: { name: string }[];
  palettes?: Record<string, Record<string, number[][]>>; budget?: object; drive?: string;
  objects?: PlacedSpec[]; later?: Record<string, PlacedSpec>; spawns?: Record<string, unknown>[]; commands: Cmd[];
}
interface PlacedSpec { def: ObjectSpec; id: string; pos?: Vec3; yaw?: number; scale?: number; tags?: string[]; on?: string }
interface Table { objects: Record<string, unknown>; built: Record<string, unknown>; natural: Record<string, unknown> }

const objectData = (inst: ObjectInstance): unknown => {
  const { pos, yaw, scale } = inst.transform;
  return {
    id: String(inst.id), key: inst.key, tags: inst.tags, pos, yaw, scale,
    colliders: worldColliders(inst).map((b) => ({ c: b.c, h: b.h, yaw: b.yaw ?? 0 })), rails: worldRails(inst),
    parts: inst.def.parts.map((p) => {
      const prim = p.prim as { type: string; c: Vec3; h: Vec3; yaw?: number; a: Vec3; b: Vec3; r: number } | undefined;
      return { ...(p.mat !== undefined ? { mat: p.mat } : {}), render: p.render !== false, ...(prim ? { box: prim.type === "box", c: prim.c ?? [0, 0, 0], h: prim.h ?? [0, 0, 0], yaw: prim.yaw ?? 0, a: prim.a ?? [0, 0, 0], b: prim.b ?? [0, 0, 0], r: prim.r ?? 0 } : {}) };
    }),
  };
};
const viewOf = (f: Frame): unknown => ({
  boxes: f.boxes, capsules: f.capsules, particles: f.particles.map((q) => ({ p: q.p, size: q.size, ramp: q.ramp, light: q.light })),
  view: { eye: f.view.eye, target: f.view.target, fov: f.view.fov, time: f.view.time, sun: f.view.sun, waterY: f.view.waterY, fogNear: f.view.fogNear, fogFar: f.view.fogFar },
  palette: { name: f.palette.name ?? null, colours: f.palette.colours, ramps: f.palette.ramps, key: f.palette.key }, materials: f.materials,
  style: f.style, fx: f.fx, passes: f.passes, target: f.target, stats: f.stats, from: f.rules.from,
});

function runScene(scene: Scene, table: Table | null): { log: string[]; bytes: Uint8Array; world: World } {
  const log: string[] = [];
  const say = (...v: unknown[]): void => { log.push(canonicalJson(JSON.parse(JSON.stringify(v)))); };
  const stub = (w: World): void => {
    for (const ent of w.entities.values()) {
      const real = ent.anim as unknown as { save(): unknown; __stub?: boolean };
      if (real.__stub) continue;
      (ent as { anim: unknown }).anim = {
        __stub: true,
        hold(clip: string, params: unknown) { say("hold", ent.id, clip, params); },
        release() { say("release", ent.id); },
        step() {},
        save: () => real.save(),
        capsules(roles: Record<string, number>, o?: { max?: number }) {
          const h = ent.size.height, p = ent.body.pos, out = [];
          for (let i = 0, n = Math.min(3, o?.max ?? 3); i < n; i += 1) out.push({ a: [p[0], p[1] + (i * h) / 3, p[2]], b: [p[0], p[1] + ((i + 1) * h) / 3, p[2]], r: ent.size.radius, mat: roles["body"] ?? 0 });
          return out;
        },
      };
    }
  };
  const note = (ent: WorldEntity): void => {
    if (!table) return;
    const spec = ent.spec;
    table.built[canonicalJson(ent.make)] = { quadruped: spec.plan === "quadruped", shoulderH: (spec.body as { shoulderH?: number }).shoulderH ?? 0, bodyR: (spec.body as { bodyR?: number }).bodyR ?? 0, height: ent.size.height, radius: ent.size.radius };
  };
  const placed = (spec: PlacedSpec, inst: ObjectInstance): void => { if (table) table.objects[spec.id] = objectData(inst); };
  const options = (o: Record<string, unknown>): Record<string, unknown> => { if (table) table.natural[`${String(o["seed"] ?? "")}|${String(o["id"])}|${String(o["kind"] ?? "animal")}`] = null; return o; };

  const build = (): { w: World; n: { v: number } } => {
    const palettes = Object.fromEntries(Object.entries(scene.palettes ?? {}).map(([name, ramps]) => [name, () => ({ ramps })]));
    const [width, height] = scene.size ?? [128, 128];
    const w = createWorld({ seed: scene.seed, width, height, ...(scene.step ? { step: scene.step } : {}), config: (scene.config ?? {}) as never, camera: scene.camera ?? {}, materials: (scene.materials ?? []) as never, palettes: palettes as never, ...(scene.budget ? { budget: scene.budget as never } : {}) });
    w.on("*", (ev) => say("ev", ev));
    w.brain("walker", (b, ent) => { const a = b.rng(`brain:${ent.id}`).f(); return { move: [dsin(b.time * 1.7 + a * 0.1), dcos(b.time * 1.1)], jump: b.steps % 240 === 100 }; });
    w.brain("sitter", (b, ent) => { if (b.steps === 50) { ent.hold = { clip: "sit", params: { low: 1 } }; ent.frozen = true; (ent.mind as Record<string, unknown>)["sat"] = b.steps; } return null; });
    const n = { v: 0 };
    w.system("spin", { order: 650, step(b) { n.v += 1; if (n.v % 60 === 0) { b.particles.emit("dust", [1, 2, 3], { count: 3 }); b.emit("tick", { n: n.v }); } }, save: () => ({ n: n.v }), load: (_b, data) => { n.v = (data as { n: number }).n; } });
    w.fx("tint", { frame: (f, _b, p) => ({ ...f, stats: { ...f.stats, boxes: f.stats.boxes + ((p as { add?: number }).add ?? 1) } }), draw: () => say("tint-draw") });
    if (scene.drive === "walk") w.drive((b) => ({ move: [dsin(b.time), dcos(b.time * 0.7)], look: [0.001, 0], jump: b.steps % 200 === 100, player: true, driver: "player" }));
    return { w, n };
  };
  const generator = {
    name: "scene",
    build(g: Gen, w: World): void {
      say("gen", g.choose("pick", ["a", "b", "c"]), g.choose("heavy", [1, 2, 3], { weights: [0, 1, 0] }), g.int("count", 1, 9), g.between("wide", 0, 2, { thing: { id: "x", tags: [] } }), g.chance("coin", 0.5), g.stream("s").f());
      g.warn("a generator's warning");
      for (const spec of scene.objects ?? []) {
        const { def, on, ...rest } = spec;
        placed(spec, g.place(defineObject(def), { ...rest, ...(on ? { on: "auto" } : {}) }));
      }
      for (const o of scene.spawns ?? []) note(g.spawn(options(o) as never));
      stub(w);
    },
  };
  let { w } = build();
  w.generate(generator);
  const renderer = {
    width: 128, height: 128,
    setTarget(a: number, b: number) { this.width = a; this.height = b; say("setTarget", a, b); }, setPalette(_c: unknown, r: unknown) { say("setPalette", r); }, setMaterials(m: unknown) { say("setMaterials", m); },
    setFx(p: unknown) { say("setFx", p); }, setStyle(s2: unknown) { say("setStyle", s2); }, setWorld(o: { boxes: unknown[]; capsules: unknown[] }) { say("setWorld", o.boxes.length, o.capsules.length); }, render(o: { time: number }) { say("render", o.time); },
  };
  const bytesOf = (b: World): Uint8Array => encode(WORLD_SNAPSHOT, { ...b.snapshot(), entities: b.snapshot().entities.map((e) => ({ ...e, anim: null })) } as never);
  let saved: string | null = null;
  for (const c of scene.commands) {
    const [op, a, b, v] = c as [string, never, never, never];
    try {
      switch (op) {
        case "step": for (let i = 0; i < a; i += 1) w.step(); break;
        case "apart": for (let i = 0; i < a; i += 1) { for (const sys of w.systems()) if (sys.enabled) w.system(sys.name)!.step(w, w.dt); w.time += w.dt; w.steps += 1; } break;
        case "sim": w.simulate(a); break;
        case "real": say("real", w.step(a)); break;
        case "set": say("set", w.set(a, b, v)); break;
        case "lock": say("lock", w.lock(a, b, v)); break;
        case "unlock": say("unlock", w.unlock(a, b)); break;
        case "unset": say("unset", w.unset(a, b)); break;
        case "locks": say("locks", w.applyLocks(a)); break;
        case "tele": w.teleport(a, b, v ?? undefined); break;
        case "remove": w.remove(a); break;
        case "rail": w.addRail(a); break;
        case "enable": say("enable", w.enable(a, b)); break;
        case "target": w.setTarget(a, b ?? undefined); break;
        case "frame": say("frame", viewOf(w.frame())); break;
        case "draw": say("drew", viewOf(w.draw(renderer as never))); break;
        case "snap": say("snap", sha(bytesOf(w))); break;
        case "save": saved = JSON.stringify(w.snapshot()); break;
        case "back": w.restore(JSON.parse(saved!)); stub(w); break;
        case "round": w.restoreBytes(w.snapshotBytes()); stub(w); break;
        case "reload": { const snap = JSON.stringify(w.snapshot()); ({ w } = build()); w.generate(generator); w.restore(JSON.parse(snap)); stub(w); break; }
        case "regen": w.generate(generator); break;
        case "explain": { const e = w.explain(a, b ? { id: b, tags: [] } : null); say("explain", { value: e.value ?? null, layer: e.layer ?? null, effective: e.effective ?? null, rule: e.rule ?? null }); break; }
        case "player": w.player = a; break;
        case "focus": w.focus = a; break;
        case "place": { const spec = scene.later![a]!; const { def, ...rest } = spec; placed(spec, w.place(defineObject(def), rest as never) as unknown as ObjectInstance); break; }
        case "hold": w.entities.get(a)!.hold = b; break;
        case "freeze": w.entities.get(a)!.frozen = b; break;
        case "key": w.input.key(a, b); break;
        case "look": w.input.look(a, b); break;
        case "rec": w.record(); break;
        case "replay": { const l = w.record(false)!; say("recorded", l.length, l[0] ?? null); w.replay(l); break; }
        case "mat": say("mat", w.mat(a)); break;
        case "emit": w.particles.emit(a, b, v); break;
        case "clear": w.particles.clear(); break;
        case "systems": say("systems", w.systems()); break;
        case "unsystem": say("unsystem", w.removeSystem(a)); break;
        case "layout": say("layout", w.layout(), w.warnings, w.boxes.length, w.rails.length); break;
        case "spawn": note(w.spawn(options(a) as never)); stub(w); break;
        case "stale": w.restore({ v: 1 } as never); break;
        case "camera": say("camera", w.camera.mode, w.camera.eye, w.camera.target, w.camera.fov); break;
        default: throw new Error(`no command ${op}`);
      }
    } catch (e) { if ((e as Error).message.startsWith("no command")) throw e; say("threw", (e as Error).message); }
  }
  say("end", w.steps, w.time, w.warnings);
  return { log, bytes: bytesOf(w), world: w };
}

// (Species comes from the entity's seed: the table says what each spawn's would be.)
const naturalOf = (scene: Scene, t: Table): void => {
  const hex = worldSeed(scene.seed);
  for (const key of Object.keys(t.natural)) {
    const [seed, id, kind] = key.split("|") as [string, string, string];
    const made = seed || `${hex}|entity:${id}`;
    t.natural[`${made}|${kind}`] = entityOf(made, { kind: kind as never }).species;
    delete t.natural[key];
  }
};
export function sceneTable(scene: Scene): Table {
  const t: Table = { objects: {}, built: {}, natural: {} };
  runScene(scene, t);
  naturalOf(scene, t);
  return t;
}
export const sceneOut = (scene: Scene): Tokens => {
  const r = runScene(scene, null);
  if (process.env["KEEL_WORLD_DUMP"]) appendFileSync(process.env["KEEL_WORLD_DUMP"], `${r.log.join("\n")}\n`);
  return [sha(new TextEncoder().encode(r.log.join("\n"))), sha(r.bytes), u(r.log.length), d(r.world.time)];
};
Object.assign(WORLD_OPS, {
  "world.scene": (([text]) => sceneOut(JSON.parse(sOf(text!).split("\u0001")[0]!) as Scene)) as Op,
  // One system alone: the systems stepped one at a time, in order, are the whole step.
  "world.alone": (([text, steps]) => {
    const scene = JSON.parse(sOf(text!).split("\u0001")[0]!) as Scene;
    const whole = runScene({ ...scene, commands: [["step", uOf(steps!)], ...scene.commands] }, null);
    const parts = runScene({ ...scene, commands: [["apart", uOf(steps!)], ...scene.commands] }, null);
    if (sha(whole.bytes) !== sha(parts.bytes)) throw new Error("world.alone: the systems stepped apart aren't the whole step");
    return [sha(whole.bytes)];
  }) as Op,
});
const box = (key: string, c: Vec3, h: Vec3, more: object = {}): ObjectSpec => ({ key, parts: [{ type: "box", c, h, mat: "stone", ...more } as never] });
const FLOOR: PlacedSpec = { id: "floor", def: box("floor", [0, -0.5, 0], [30, 0.5, 30]), tags: ["ground"] };
const PALETTES = { dusk: { sky: [[10, 10, 40], [40, 40, 90], [90, 90, 150], [160, 160, 200], [230, 230, 255]], moss: [[10, 30, 10], [30, 80, 30], [90, 160, 90]] }, plain: { grey: [[0, 0, 0], [255, 255, 255]] } };
const MATERIALS = [{ name: "stone", rough: 0.9 }, { name: "wood", rough: 0.6 }, { name: "fur", rough: 0.5, sheen: 0.2 }];

export function worldSceneScenes(): Scene[] {
  const walk: Scene = {
    seed: "7", drive: "walk", materials: MATERIALS, palettes: PALETTES,
    objects: [FLOOR, { id: "wall", def: box("wall", [0, 1.5, 0], [0.25, 1.5, 4]), pos: [4, 0, 0], yaw: 0.3, tags: ["wood"] }, { id: "crate", def: { ...box("crate", [0, 0.4, 0], [0.4, 0.4, 0.4]), rails: [[[0, 1, -2], [0, 1, 2]]] }, pos: [-3, 0, 1], yaw: 1.2, scale: 1.25, on: "auto" }],
    spawns: [{ id: "cat", kind: "animal", species: "cat", pos: [0, 0.1, 0], brain: "walker", materials: { body: "fur" } }, { id: "me", kind: "humanoid", pos: [2, 0.1, 2], yaw: 0.5, player: true, tags: ["hero", "hero"], materials: { body: "stone", cloth: "wood" } }, { id: "bear", kind: "animal", species: "bear", pos: [-4, 0.1, -3], brain: "sitter", tuning: { runSpeed: 2.5 } }],
    commands: [["camera"], ["frame"], ["step", 30], ["frame"], ["snap"], ["set", "runtime", "system.physics.gravity", 14], ["step", 60], ["camera"], ["save"], ["step", 40], ["snap"], ["back"], ["step", 40], ["snap"], ["round"], ["step", 20], ["reload"], ["step", 200], ["draw"], ["target", 96, 64], ["draw"], ["set", "runtime", "render.palette", "plain"], ["draw"], ["draw"], ["snap"]],
  };
  const same: Scene = { ...walk, commands: walk.commands.filter((c, i, all) => !["save", "back", "round", "reload"].includes(c[0]) && !(all[i - 1]?.[0] === "save")) };
  const frame: Scene = {
    seed: "frames", size: [64, 64], materials: MATERIALS, palettes: PALETTES, camera: { frame: { turn: 0.6 } },
    config: { project: { "system.camera.mode": "frame", "system.camera.cycle": 0.4, "system.camera.frameTag": "star", "render.fx": ["glow", { name: "tint", add: 3 }, "nope"], "fx.fog": true, "fx.glow": { amount: 2 } }, "tag:hedge": { material: "wood" }, "id:b": { static: true } },
    objects: [FLOOR, { id: "hedge", def: box("hedge", [0, 1, 0], [2, 1, 0.3]), pos: [0, 0, 2.2], tags: ["hedge"] }, { id: "ghost", def: { key: "ghost", parts: [{ type: "capsule", a: [0, 0, 0], b: [0, 1, 0], r: 0.2, mat: "wood" } as never, { type: "box", c: [0, 0, 0], h: [1, 1, 1], render: false } as never] }, pos: [-2, 0, -2], yaw: 2 }],
    later: { late: { id: "late", def: box("late", [0, 0.5, 0], [0.5, 0.5, 0.5]), pos: [6, 0, 6] } },
    spawns: [{ id: "a", kind: "animal", species: "cat", pos: [0, 0.1, 1.5], tags: ["star"], brain: "walker" }, { id: "b", kind: "humanoid", pos: [3, 0.1, 0], tags: ["star"] }, { id: "c", kind: "animal", species: "fox", pos: [-3, 0.1, 3], body: false, brain: "walker" }, { id: "d", kind: "animal", species: "rabbit", pos: [5, 2, 5], brain: "walker", tuning: { radius: 0.2 } }],
    commands: [["step", 10], ["frame"], ["emit", "spark", [0, 1, 0], { count: 5, spread: 2, vel: [1, 0, 0] }], ["step", 90], ["frame"], ["snap"], ["set", "id:c", "show", false], ["lock", "tag:hedge", "collide", false], ["set", "id:d", "collide", false], ["step", 60], ["frame"], ["layout"], ["set", "runtime", "fx.fog", false], ["frame"], ["place", "late"], ["rail", [[0, 1, 0], [3, 1, 0]]], ["step", 5], ["layout"], ["save"], ["remove", "late"], ["step", 5], ["layout"], ["back"], ["layout"], ["snap"], ["explain", "render.outline"], ["explain", "system.camera.mode"], ["set", "runtime", "render.outline", 2], ["explain", "render.outline"], ["set", "runtime", "render.rampLength", 2], ["frame"], ["set", "runtime", "render.palette", "none"], ["frame"], ["step", 200], ["frame"], ["systems"], ["enable", "camera", false], ["step", 10], ["unsystem", "spin"], ["step", 70], ["snap"]],
  };
  const device: Scene = {
    seed: "keys", palettes: { dusk: PALETTES.dusk }, budget: { capsules: 12, boxes: 2 },
    objects: [FLOOR, { id: "w1", def: box("w1", [0, 1, 0], [1, 1, 1]), pos: [5, 0, 0] }, { id: "w2", def: box("w2", [0, 1, 0], [1, 1, 1]), pos: [-5, 0, 0] }],
    spawns: [{ id: "you", kind: "humanoid", pos: [0, 0.1, 0], player: true }, { id: "n1", kind: "animal", species: "dog", pos: [1, 0.1, 1], brain: "walker" }, { id: "n2", kind: "animal", species: "deer", pos: [2, 0.1, 1], brain: "walker" }, { id: "n3", kind: "animal", species: "mouse", pos: [3, 0.1, 1] }],
    commands: [["rec"], ["key", "KeyW", true], ["look", 20, -4], ["step", 60], ["key", "KeyW", false], ["key", "Space", true], ["step", 10], ["key", "Space", false], ["frame"], ["step", 30], ["replay"], ["step", 60], ["frame"], ["hold", "you", { clip: "wave" }], ["step", 3], ["snap"], ["real", 0.05], ["real", 0.5], ["real", -1], ["sim", 0.5], ["mat", "none"], ["mat", 3], ["tele", "you", [9, 3, 9], 1], ["tele", "ghost", [0, 0, 0]], ["step", 40], ["remove", "n1"], ["focus", "n2"], ["step", 40], ["frame"], ["player", "n3"], ["step", 10], ["snap"], ["spawn", { id: "you", kind: "animal" }], ["spawn", { id: "w1", kind: "animal" }], ["spawn", { id: "n9", kind: "animal", species: "cat", pos: [0, 1, 0] }], ["step", 10], ["stale"], ["regen"], ["layout"], ["step", 10], ["snap"]],
  };
  const locked: Scene = {
    seed: "locks", config: "project/system.physics.waterY=1;scene/render.fog=~[2,30];scene/pick=b;tag:beast/species=dog", palettes: PALETTES, materials: MATERIALS,
    objects: [FLOOR], spawns: [{ id: "swim", kind: "animal", tags: ["beast"], pos: [0, 0.1, 0], brain: "walker", seed: "hello" }, { id: "tall", kind: "animal", size: 1.2, pins: { ears: "big" }, pos: [2, 0.1, 0], brain: "walker" }],
    commands: [["step", 120], ["explain", "species", "swim"], ["explain", "render.screen"], ["snap"], ["locks", "project/render.dither=0.5;runtime/system.camera.mode=~first;scene/pick=c;project/system.physics.waterY=2"], ["step", 30], ["frame"], ["set", "runtime", "system.camera.mode", "orbit"], ["step", 30], ["frame"], ["set", "runtime", "system.physics.waterY", 3], ["unlock", "project", "system.physics.waterY"], ["unset", "runtime", "render.fog"], ["set", "runtime", "system.camera.mode", "chase"], ["step", 30], ["frame"], ["regen"], ["layout"], ["step", 60], ["snap"]],
  };
  return [walk, same, frame, device, locked];
}
export function worldRuntimeCases(line: (op: string, tokens: string[]) => string): string[] {
  const out: string[] = [];
  const scenes = worldSceneScenes();
  const with_table = (sc: Scene): string => s(`${JSON.stringify(sc)}\u0001${JSON.stringify(sceneTable(sc))}`);
  for (const sc of scenes) out.push(line("world.scene", [with_table(sc)]));
  // (Saved, reloaded into a new world and gone on: the bytes of the run that never stopped.)
  if (sha(runScene(scenes[0]!, null).bytes) !== sha(runScene(scenes[1]!, null).bytes)) throw new Error("world: a run saved and reloaded isn't the run that wasn't");
  for (const sc of scenes.slice(0, 2)) out.push(line("world.alone", [with_table({ ...sc, commands: [["snap"]] }), u(90)]));
  return out;
}
