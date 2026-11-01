// The TypeScript side of packages/world: what native/keel/test/vectors/world_ops.cpp is held to.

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
