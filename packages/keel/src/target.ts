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
  /** Files only the owner can supply, such as a BIOS, under ~/.keel/testers. Never downloaded. */
  readonly testerFiles?: readonly string[];
  /** The toolchain and tester `molten tools` installs on first use, each pinned by sha256, or a gap that says why not. */
  readonly tools?: readonly TargetTool[];
}

/** One download a tool is made from. `unix` as a platform means any Mac or Linux machine. */
export interface TargetToolFile {
  readonly url: string;
  readonly sha256: string;
  readonly bytes?: number;
  readonly unpack?: "tar.gz" | "tar.xz" | "tar" | "zip" | "file" | "appimage";
  readonly strip?: number;
  readonly into?: string;
  readonly as?: string;
  readonly pick?: readonly string[];
}

export interface TargetTool {
  readonly id: string;
  readonly role: "toolchain" | "tester";
  readonly name?: string;
  readonly version: string;
  /** pc: the PC's WSL distro. pc-windows: the PC's Windows side. Left out: wherever a platform below matches. */
  readonly host?: string;
  readonly check?: string;
  readonly env?: string;
  readonly needs?: readonly string[];
  readonly build?: string;
  readonly from?: string;
  /** Why nothing is pinned to install yet. A tool has assets or a gap. */
  readonly gap?: string;
  readonly assets?: Readonly<Record<string, readonly TargetToolFile[]>>;
}

const UNPACK = ["tar.gz", "tar.xz", "tar", "zip", "file", "appimage"];
const PLATFORMS = ["darwin-arm64", "darwin-x64", "linux-x64", "linux-arm64", "windows-x64", "unix"];

function checkTools(tools: unknown, bad: (field: string) => never): void {
  if (tools === undefined) return;
  if (!Array.isArray(tools)) bad("tools");
  for (const [i, tool] of (tools as TargetTool[]).entries()) {
    const at = `tools[${i}]`;
    if (typeof tool !== "object" || tool === null) bad(at);
    if (!/^[a-z0-9][a-z0-9._-]*$/.test(tool.id ?? "")) bad(`${at}.id`);
    if (tool.role !== "toolchain" && tool.role !== "tester") bad(`${at}.role`);
    if (typeof tool.version !== "string" || tool.version.length === 0) bad(`${at}.version`);
    const assets = tool.assets ?? {};
    if (Object.keys(assets).length === 0 && !tool.gap) bad(`${at}: a tool without assets says why in gap`);
    if (Object.keys(assets).length > 0 && !/^[A-Za-z0-9._-]+$/.test(tool.version)) bad(`${at}.version is a folder name`);
    for (const [platform, files] of Object.entries(assets)) {
      if (!PLATFORMS.includes(platform) || !Array.isArray(files) || files.length === 0) bad(`${at}.assets.${platform}`);
      for (const f of files) {
        if (!/^https:\/\//.test(f.url)) bad(`${at}: ${f.url} is an https release URL`);
        if (!/^[0-9a-f]{64}$/.test(f.sha256)) bad(`${at}: ${f.url} has a sha256`);
        if (f.unpack !== undefined && !UNPACK.includes(f.unpack)) bad(`${at}.unpack`);
        if (f.bytes !== undefined && !Number.isSafeInteger(f.bytes)) bad(`${at}.bytes`);
      }
    }
  }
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
  checkTools((t as { tools?: unknown }).tools, bad);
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
