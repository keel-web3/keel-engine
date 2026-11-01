// Suites whose TypeScript lives in the separate public repo keel-modules (MIT), and isn't copied here. A clean checkout has no such
// repo beside it, so regenerating those suites is optional: the .vec files are committed as generated, C++ runs them on every host,
// and generate.ts and run.ts report them as kept or skipped, never as passed.
//
// vectors/keel-modules.json pins the sha256 of each source file the suites were made from. The ops load only when the file found
// matches the pin, so a keel-modules that has moved on can't quietly change or fail a suite: `generate.ts --follow` moves the pin.
// The repo is found from KEEL_MODULES_DIR, or as keel-modules in any folder above this one.

import { createHash } from "node:crypto";
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const HERE = dirname(fileURLToPath(import.meta.url));
const PIN = join(HERE, "..", "keel-modules.json");
export const MODULE_FILES = { "tree-growth": "modules/keel-web3/generative/tree-growth/src/index.ts", "tree-render": "modules/keel-web3/render/tree-render/src/index.ts" } as const;
const FILES = Object.values(MODULE_FILES);
const FIRST = MODULE_FILES["tree-growth"];

function findRepo(): string | null {
  const given = process.env.KEEL_MODULES_DIR;
  if (given) return existsSync(join(given, FIRST)) ? resolve(given) : null;
  for (let at = HERE; ; at = dirname(at)) {
    if (existsSync(join(at, "keel-modules", FIRST))) return join(at, "keel-modules");
    if (dirname(at) === at) return null;
  }
}

const REPO = findRepo();
const hashOf = (file: string): string => createHash("sha256").update(readFileSync(file)).digest("hex");
const pinned = (): Record<string, string> => (JSON.parse(readFileSync(PIN, "utf8")) as { files: Record<string, string> }).files;
export const FOLLOW = process.argv.includes("--follow");

/** "here": the pinned source is reachable. "moved": keel-modules is here at other bytes. "absent": it isn't here. */
export const SOURCE_STATE: "here" | "moved" | "absent" = REPO === null ? "absent" : FOLLOW || FILES.every((f) => hashOf(join(REPO, f)) === pinned()[f]) ? "here" : "moved";

/** The module's source, or null unless SOURCE_STATE is "here". */
export async function moduleSource(name: keyof typeof MODULE_FILES): Promise<unknown> {
  return REPO !== null && SOURCE_STATE === "here" ? import(pathToFileURL(join(REPO, MODULE_FILES[name])).href) : null;
}

/** Writes the pin from what's found: only `generate.ts --follow`. */
export function writePin(): void {
  if (REPO === null) return;
  writeFileSync(PIN, `${JSON.stringify({ repo: "https://github.com/Ravonus/keel-modules", license: "MIT", files: Object.fromEntries(FILES.map((f) => [f, hashOf(join(REPO, f))])) }, null, 1)}\n`);
}
