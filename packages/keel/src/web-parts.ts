// Dual modules on the web route. A page gets a dual module's catalog JavaScript, unchanged, plus its WebAssembly part and glue as more verified
// items in the same document, and a small loader that joins them (web-parts-loader.mjs). The shell's child frame has connect-src 'none', so a
// part can't be fetched: it has to travel in the document, and an application/wasm item is what turns on 'wasm-unsafe-eval' there.
//
// A part goes in only when the module's built bytes are the ones the catalog pairs with it. Anything else proved nothing about that part, so
// the module stays JavaScript and the report says so. Nothing on the on-chain route imports this file.

import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { build } from "esbuild";
import { buildKeelInlineModuleFragment } from "@keel/sdk/inline-viewer-graph";
import type { PageParts } from "./document.ts";
import { ENGINE_CATALOG_V2_FILE, ENGINE_DUAL_FILE } from "./catalog-v2.ts";
import type { EngineCatalogV2 } from "./catalog-v2.ts";
import { sha256, GLUE_PART, KERNELS_PART } from "./envelope.ts";

const LOADER = join(dirname(fileURLToPath(import.meta.url)), "web-parts-loader.mjs");
const LOADER_ID = "keel-parts/loader";
/** Just after keel/runtime, at -32000, which puts KEEL_ENGINE on the page, and before everything else. */
const LOADER_WEIGHT = -31999;

export interface WebPart {
  readonly id: string;
  readonly kernels: readonly string[];
  readonly wasm: Uint8Array;
  readonly glue: Uint8Array;
  readonly source: string;
  /** The JavaScript this part was proved against. */
  readonly js: string;
}

export interface WebPartsReport {
  readonly modules: ReadonlyArray<{ readonly id: string; readonly kernels: readonly string[]; readonly wasm: number; readonly glue: number }>;
  /** Dual modules in this game that stayed JavaScript, and why. */
  readonly skipped: ReadonlyArray<{ readonly id: string; readonly why: string }>;
  /** Modules the shell would refuse to run, so the page's loader runs them. See shellRefuses. */
  readonly loaderRuns: readonly string[];
}

interface PartsIndex { readonly modules: ReadonlyArray<{ id: string; kernels: string[]; wasm: { file: string; digest: string }; glue: { file: string; digest: string }; source: string }> }

/** Every dual part in this checkout, each checked against its digest and matched to the JavaScript in catalog-v2. */
export async function readWebParts(engineRoot: string): Promise<Map<string, WebPart>> {
  const json = (file: string) => JSON.parse(readFileSync(join(engineRoot, file), "utf8"));
  const index = json(ENGINE_DUAL_FILE) as PartsIndex, catalog = json(ENGINE_CATALOG_V2_FILE) as EngineCatalogV2;
  const out = new Map<string, WebPart>();
  for (const m of index.modules) {
    const entry = catalog.modules.find((e) => e.id === m.id);
    const js = entry?.envelope.parts.js?.find((p) => p.name === "main")?.digest;
    if (!js) throw new Error(`${m.id} has a part and no JavaScript in ${ENGINE_CATALOG_V2_FILE}.`);
    const wasm = new Uint8Array(readFileSync(join(engineRoot, m.wasm.file))), glue = new Uint8Array(readFileSync(join(engineRoot, m.glue.file)));
    if ((await sha256(wasm)) !== m.wasm.digest) throw new Error(`${m.wasm.file} doesn't hash to its digest.`);
    if ((await sha256(glue)) !== m.glue.digest) throw new Error(`${m.glue.file} doesn't hash to its digest.`);
    out.set(m.id, { id: m.id, kernels: m.kernels, wasm, glue, source: m.source, js });
  }
  return out;
}

export const partSlug = (id: string): string => id.replace(/^keel\//, "");

/**
 * The shell's own test for module syntax. A classic script has none, so a hit here is a string that looks like some: keel/bake's bytes hold a
 * template with "}import(", which makes the shell throw "uses unsupported module syntax" and fail the whole page. The bytes are the catalog's and
 * the shell is SDK code, so on this route such a module travels as data and the page's loader runs it, still checked by the shell like any item.
 */
export const shellRefuses = (bytes: Uint8Array): boolean => /(^|[;\n}])\s*(?:import|export)\b/u.test(new TextDecoder().decode(bytes));

/** The loader for these parts and modules, as one classic script. */
export async function webPartsLoaderScript(parts: readonly WebPart[], scripts: readonly string[] = []): Promise<Uint8Array> {
  const table = Object.fromEntries(parts.map((p) => [p.id, { wasm: `keel-parts/${partSlug(p.id)}.wasm`, glue: `keel-parts/${partSlug(p.id)}.glue`, kernels: p.kernels }]));
  const result = await build({
    stdin: { contents: `import { webPartsLoader } from ${JSON.stringify(LOADER)};\nwebPartsLoader(${JSON.stringify(table)}, ${JSON.stringify(scripts)});\n`, resolveDir: dirname(LOADER), loader: "js" },
    bundle: true, write: false, format: "iife", platform: "browser", target: "es2022", minify: true, legalComments: "none", logLevel: "silent",
  });
  const script = result.outputFiles[0]!.contents;
  if (shellRefuses(script)) throw new Error("The shell would refuse the web parts loader.");
  return script;
}

/** Everything a page adds: the loader, then each part's bytes and glue as verified assets, which the shell checks and doesn't run. */
export async function pagePartsFor(parts: readonly WebPart[], bundles: readonly { readonly manifest: { readonly id: string }; readonly bytes: Uint8Array }[]): Promise<PageParts> {
  const refused = bundles.filter((b) => shellRefuses(b.bytes));
  if (!parts.length && !refused.length) return { fragments: [], assets: [], loaderRuns: new Set() };
  const loaderRuns = refused.map((b) => b.manifest.id);
  const fragment = await buildKeelInlineModuleFragment({ moduleId: LOADER_ID, version: "0.0.0", mediaType: "text/javascript", decodedBytes: await webPartsLoaderScript(parts, loaderRuns), compression: "none", execution: "classic", phase: "data", weight: LOADER_WEIGHT });
  const asset = (id: string, mediaType: string, source: Uint8Array) => ({ id, mediaType, source, compression: "gzip" as const });
  return {
    fragments: [fragment],
    assets: [
      ...parts.flatMap((p) => [asset(`keel-parts/${partSlug(p.id)}.wasm`, "application/wasm", p.wasm), asset(`keel-parts/${partSlug(p.id)}.glue`, "application/octet-stream", p.glue)]),
      ...refused.map((b) => asset(b.manifest.id, "application/octet-stream", b.bytes)),
    ],
    loaderRuns: new Set(loaderRuns),
  };
}

export const dualParts = (part: WebPart) => [
  { form: "js", name: GLUE_PART, bytes: part.glue, source: part.source },
  { form: "wasm", name: KERNELS_PART, bytes: part.wasm, source: part.source },
] as const;
