// The TypeScript side of packages/input: what native/keel/test/vectors/input_ops.cpp is held to. The C++ saves and reloads its state
// mid-run; the TypeScript runs straight through, so an answer that matches shows the reload changed nothing.

import { GAME_KEYS, codeOf, createArbiter, createInput } from "../../packages/input/src/index.ts";
import type { KeyLike, PadState } from "../../packages/input/src/index.ts";
import { sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, type Op } from "./tokens.ts";

type Ev = [string, ...unknown[]];

export const INPUT_OPS: Record<string, Op> = {
  "input.keys": () => Object.entries(GAME_KEYS).map(([code, action]) => s(`${code}=${action}`)),
  "input.code": ([list]) => (JSON.parse(sOf(list!)) as KeyLike[]).map((k) => s(codeOf(k) ?? "-")),
  "input.arbiter": ([idle, start, dt, reals]) => {
    const a = createArbiter({ idle: dOf(idle!), start: sOf(start!) as "player" | "autopilot" }), out: string[] = [];
    for (const c of sOf(reals!)) { if (c === "t") a.takeOver(); else if (c === "g") a.giveBack(); else a.update(dOf(dt!), c === "1"); out.push(`${a.driver}:${d(a.idleFor)}`); }
    return [s(out.join(";"))];
  },
  "input.run": ([options, script, _saveAt]) => {
    const input = createInput(JSON.parse(sOf(options!))), out: number[] = [], text: string[] = [];
    for (const [kind, a, b] of JSON.parse(sOf(script!)) as Ev[]) {
      if (kind === "key") out.push(input.key(a as KeyLike, b as boolean) ? 1 : 0);
      else if (kind === "look") input.look(a as number, b as number);
      else if (kind === "touch") input.touchLook(a as number, b as number);
      else if (kind === "stick") input.stick(a as number, b as number);
      else if (kind === "tap") input.tap();
      else if (kind === "pad") input.pad(a as PadState | null);
      else if (kind === "blur") input.blur();
      else {
        const it = input.sample(a as number, b as number);
        out.push(...it.move, ...it.axes, ...it.look, it.jump ? 1 : 0, it.hold ? 1 : 0, it.sprint ? 1 : 0, it.player ? 1 : 0, input.arbiter.idleFor);
        text.push(it.driver);
      }
    }
    return [sha(new Float64Array(out)), s(text.join(",")), u(out.length)];
  },
};
