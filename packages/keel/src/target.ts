// Target profiles: recipes/targets/<id>.json, keel-target@1. One recipe or module builds for any target. `onchain` is the default and keeps
// every on-chain gate, and the route is part of the profile, so an off-chain build can't reach the publish path by accident.
// (Not packages/core's TARGET_PROFILES: those are art presets. A profile here says how and for what a build runs.)

import { existsSync, readFileSync, readdirSync } from "node:fs";
import { join } from "node:path";
import { EngineError } from "./engine-errors.ts";
import { ENVELOPE_FORMS } from "./envelope.ts";
import type { EnvelopeForm } from "./envelope.ts";

export const TARGET_FORMAT = "keel-target@1";
export const DEFAULT_TARGET = "onchain";
const MODES = ["live", "first_run", "build"];
const BUILDERS = ["onchain", "document", "cmake-wasm", "cmake-native", "gbdk", "devkitarm", "sgdk", "pvsneslib", "libdragon", "psn00bsdk", "yaul", "blocksds", "pspdev", "libogc", "libctru", "ps2sdk", "kallistios", "nxdk", "wut", "psl1ght", "libxenon", "browser", "pack", "none"];
/** Molten's own builders: `molten build --target`, not this one. */
export const MOLTEN_BUILDERS = ["gbdk", "devkitarm", "sgdk", "pvsneslib", "libdragon", "psn00bsdk", "yaul", "blocksds", "pspdev", "libogc", "libctru", "ps2sdk", "kallistios", "nxdk", "wut", "psl1ght", "libxenon", "browser", "pack"];

export interface TargetProfile {
  readonly format: typeof TARGET_FORMAT;
  readonly id: string;
  readonly label: string;
  readonly route: "onchain" | "offchain";
  readonly generate: "live" | "first_run" | "build";
  /** What this target runs, in load order. A form that isn't here is refused at build time. */
  readonly forms: readonly EnvelopeForm[];
  readonly builder: string;
  /** The largest build allowed, or null for none fixed. */
  readonly maxBytes: number | null;
  readonly poolBytes?: number;
  readonly limits: readonly string[];
  readonly judgedOn: readonly string[];
  readonly prepare?: readonly string[];
  readonly fix?: readonly string[];
  /** A row of TARGETS.md's class table: which shared rules this target takes. */
  readonly class?: string;
  /** open, homebrew, store or licensed. */
  readonly lane?: string;
  readonly tester?: string | null;
  readonly pack?: string;
  readonly budgets?: Readonly<Record<string, number>>;
}

export function checkTarget(value: unknown, where = "profile"): TargetProfile {
  const t = value as TargetProfile;
  const bad = (field: string): never => { throw new EngineError("TGT302", `${where}: ${field}`); };
  if (t === null || typeof t !== "object" || t.format !== TARGET_FORMAT) bad("format");
  if (typeof t.id !== "string" || !/^[a-z0-9.-]+$/.test(t.id)) bad("id");
  if (t.route !== "onchain" && t.route !== "offchain") bad("route");
  if (!MODES.includes(t.generate)) bad("generate");
  if (!BUILDERS.includes(t.builder)) bad("builder");
  if (!Array.isArray(t.forms) || t.forms.length === 0 || t.forms.some((f) => !ENVELOPE_FORMS.includes(f))) bad("forms");
  if (t.maxBytes !== null && !Number.isSafeInteger(t.maxBytes)) bad("maxBytes");
  if ((t.id === DEFAULT_TARGET) !== (t.route === "onchain")) bad("route: only onchain takes the on-chain route");
  if (t.route === "onchain" && t.maxBytes !== 2_000_000) bad("maxBytes: the on-chain ceiling is 2,000,000");
  for (const key of ["prepare", "fix", "limits", "judgedOn"] as const) {
    const list = t[key];
    if (list !== undefined && (!Array.isArray(list) || list.some((l) => typeof l !== "string"))) bad(key);
  }
  return t;
}

const folder = (engineRoot: string) => join(engineRoot, "recipes", "targets");

export function targetIds(engineRoot: string): string[] {
  return readdirSync(folder(engineRoot)).filter((f) => f.endsWith(".json")).map((f) => f.slice(0, -5)).sort();
}

export function loadTarget(engineRoot: string, id: string = DEFAULT_TARGET): TargetProfile {
  const file = join(folder(engineRoot), `${id}.json`);
  if (!/^[a-z0-9.-]+$/.test(id) || !existsSync(file)) throw new EngineError("TGT301", `${id}. There are: ${targetIds(engineRoot).join(", ")}`);
  let parsed: unknown;
  try { parsed = JSON.parse(readFileSync(file, "utf8")); } catch (e) { throw new EngineError("TGT302", `${id}: ${String(e)}`); }
  const t = checkTarget(parsed, `${id}.json`);
  if (t.id !== id) throw new EngineError("TGT302", `${id}.json says it is ${t.id}`);
  return t;
}

/** What the publish path calls first. Only the on-chain route gets through, and there's no flag to skip this. */
export function requireOnchainRoute(target: TargetProfile): void {
  if (target.route !== "onchain") throw new EngineError("TGT303", target.id);
}
