// The off-chain route: one recipe or module, built for a target that isn't the chain. It shares no path with publishing. It writes under
// <out>/targets/<target>/, every report says `publishable: false`, and a game going on chain rebuilds through `--target onchain`.
//
//   document       a game as a page, from verified module bytes, each module also as an envelope
//   cmake-wasm     a C++ target through emcc, as a WASM envelope with its thin loader
//   cmake-native   a C++ target through this host's compiler, as a native envelope
//
// Every target reports its size, and the report is measured from the files written. `reaches` comes from scanning those files too, so "no
// wallet, contract or RPC" is a thing read off the output and not a promise.

import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from "node:fs";
import { basename, join } from "node:path";
import { brotliCompressSync, constants, gzipSync } from "node:zlib";
import { bundleModule } from "./bundle.ts";
import { buildGameDocument, closureOf } from "./document.ts";
import { EngineError } from "./engine-errors.ts";
import { encodeEnvelope, envelopeDigest, envelopeForm, makeEnvelope, pickForm } from "./envelope.ts";
import type { Envelope, PartInput } from "./envelope.ts";
import { buildVerifiedModule } from "./pipeline.ts";
import { checkTarget, MOLTEN_BUILDERS } from "./target.ts";
import { dualParts, pagePartsFor, readWebParts } from "./web-parts.ts";
import type { WebPart, WebPartsReport } from "./web-parts.ts";
import type { TargetProfile } from "./target.ts";
import type { WorkspaceModule } from "./workspace.ts";

export interface TargetBuildOptions {
  readonly engineRoot: string;
  readonly target: TargetProfile;
  readonly workspace: readonly WorkspaceModule[];
  readonly out: string;
  /** A game module's id: the page builder. */
  readonly game?: string;
  /** A CMake target: the C++ builders. */
  readonly native?: string;
  /** Reuse a CMake build folder. Default: <out>/targets/<target>/.build, removed afterwards. */
  readonly buildDir?: string;
  /** keel_generate_tool, to make the pack `build` mode reads when the profile prepares anything at build time. */
  readonly generateTool?: string;
  /** A pack built earlier, shipped as it is. It's held to the target like one built here. */
  readonly pack?: string;
  /** A game's own { prepare, fix } lines, added to the target's. */
  readonly overlay?: string;
  readonly dev?: boolean;
  readonly minify?: boolean;
  readonly entryExport?: string;
  /** Leave dual modules' WebAssembly out of a page, so it runs JavaScript alone. */
  readonly noParts?: boolean;
}

export interface BuiltFile { readonly path: string; readonly bytes: number; readonly gzip: number; readonly brotli: number; readonly sha256: string }

export interface TargetReport {
  readonly schema: "keel-target-build@1";
  readonly target: string;
  readonly route: "offchain";
  /** Always false. The publish path takes on-chain builds only. */
  readonly publishable: false;
  readonly builder: string;
  readonly name: string;
  readonly generate: string;
  readonly files: readonly BuiltFile[];
  readonly totals: { readonly bytes: number; readonly gzip: number; readonly brotli: number };
  readonly envelopes: ReadonlyArray<{ readonly id: string; readonly version: string; readonly form: string; readonly runs: string; readonly digest: string; readonly file: string }>;
  /** What the output reaches for, read from its bytes. Each list is empty for a page that needs no wallet, contract or RPC. */
  readonly reaches: { readonly wallet: readonly string[]; readonly contract: readonly string[]; readonly rpc: readonly string[] };
  /** The WebAssembly parts a page carries, on a target whose forms lead with wasm. */
  readonly parts?: WebPartsReport;
}

export interface TargetBuild { readonly dir: string; readonly report: TargetReport }

const WALLET = [/window\.ethereum/, /eth_requestAccounts/, /eth_sendTransaction/, /personal_sign/, /wallet_[a-zA-Z]+/, /walletconnect/i];
const CONTRACT = [/eth_call/, /tokenURI\s*\(/, /KeelHold\b/, /web3:\/\//];
const RPC = [/eth_blockNumber/, /eth_chainId/, /JsonRpcProvider/, /jsonrpc/, /infura\.io/, /alchemy\.com/];

/** Which patterns these bytes hold. Text search over the raw bytes and over the gzip'd modules a page carries as base64 isn't possible without running them, so a page's modules are scanned as source. */
export function reachesOf(texts: readonly string[]): TargetReport["reaches"] {
  const hits = (list: readonly RegExp[]) => [...new Set(texts.flatMap((t) => list.flatMap((r) => t.match(r)?.slice(0, 1) ?? [])))].sort();
  return { wallet: hits(WALLET), contract: hits(CONTRACT), rpc: hits(RPC) };
}

const sha = (bytes: Uint8Array) => `0x${createHash("sha256").update(bytes).digest("hex")}`;

function measure(dir: string, prefix = ""): BuiltFile[] {
  const out: BuiltFile[] = [];
  for (const name of readdirSync(dir).sort()) {
    if (name.startsWith(".") || name === "target-report.json") continue;
    const at = join(dir, name), rel = prefix ? `${prefix}/${name}` : name;
    if (statSync(at).isDirectory()) { out.push(...measure(at, rel)); continue; }
    const b = readFileSync(at);
    out.push({ path: rel, bytes: b.length, gzip: gzipSync(b, { level: 9 }).length, brotli: brotliCompressSync(b, { params: { [constants.BROTLI_PARAM_QUALITY]: 11 } }).length, sha256: sha(b) });
  }
  return out;
}

function overlaid(target: TargetProfile, overlay: string | undefined): TargetProfile {
  if (!overlay) return target;
  const more = JSON.parse(readFileSync(overlay, "utf8")) as { prepare?: string[]; fix?: string[] };
  return checkTarget({ ...target, prepare: [...(target.prepare ?? []), ...(more.prepare ?? [])], fix: [...(target.fix ?? []), ...(more.fix ?? [])] }, overlay);
}

const safeName = (id: string) => id.replaceAll("/", "-");

async function writeEnvelope(dir: string, id: string, envelope: Envelope, blobs: ReadonlyMap<string, Uint8Array>, target: TargetProfile): Promise<TargetReport["envelopes"][number]> {
  const runs = pickForm(envelope, target.forms);
  const file = `envelopes/${safeName(id)}.kenv`;
  mkdirSync(join(dir, "envelopes"), { recursive: true });
  writeFileSync(join(dir, file), await encodeEnvelope(envelope, blobs));
  return { id, version: envelope.version, form: envelopeForm(envelope), runs, digest: await envelopeDigest(envelope), file };
}

async function moduleEnvelope(mod: WorkspaceModule, options: TargetBuildOptions, dual: ReadonlyMap<string, WebPart>, parts: { used: WebPart[]; skipped: Array<{ id: string; why: string }> }) {
  const { engineRoot, workspace, dev, minify } = options;
  const built = dev ? await bundleModule(mod, workspace, { minify: minify ?? true }) : await buildVerifiedModule(mod, workspace, engineRoot);
  const vectors = join(mod.dir, "test", "vectors.mjs");
  const part = dual.get(mod.manifest.id);
  // A part is proved against one module's bytes, and only those.
  const paired = part && "outputDigest" in built && built.outputDigest === part.js;
  if (part && paired) parts.used.push(part);
  else if (part) parts.skipped.push({ id: part.id, why: dev ? "a dev build isn't the catalog's bytes" : "this module's bytes aren't the ones the catalog pairs with its part" });
  return makeEnvelope({
    id: mod.manifest.id,
    version: mod.manifest.version,
    contract: { exports: [...mod.manifest.provides], vectors: existsSync(vectors) ? sha(readFileSync(vectors)) : null },
    parts: [{ form: "js", bytes: built.bytes, source: "sourceDigest" in built ? built.sourceDigest : "dev" }, ...(part && paired ? dualParts(part) : [])],
  });
}

async function buildDocument(dir: string, options: TargetBuildOptions, target: TargetProfile): Promise<{ envelopes: TargetReport["envelopes"]; texts: string[]; parts?: WebPartsReport }> {
  const { game, workspace, engineRoot, dev, minify, entryExport } = options;
  if (!game) throw new EngineError("TGT304", `${target.id} builds a page: name a game, or pass --native <cmake target>`);
  const wantsParts = target.forms[0] === "wasm" && !options.noParts;
  const dual = wantsParts ? await readWebParts(engineRoot) : new Map<string, WebPart>();
  const parts = { used: [] as WebPart[], skipped: [] as Array<{ id: string; why: string }> };
  const made = [];
  for (const mod of closureOf(game, workspace)) made.push({ mod, ...await moduleEnvelope(mod, options, dual, parts) });
  const loaderRuns: string[] = [];
  const doc = await buildGameDocument(game, workspace, {
    minify: minify ?? true, engineRoot, modules: dev ? "dev" : "verified", ...(entryExport ? { entryExport } : {}),
    pageParts: async (bundles) => { const page = await pagePartsFor(parts.used, bundles); loaderRuns.push(...page.loaderRuns); return page; },
  });
  writeFileSync(join(dir, "index.html"), doc.html);
  const envelopes: Array<TargetReport["envelopes"][number]> = [];
  const texts = [new TextDecoder().decode(doc.html)];
  const wasm = new Set(parts.used.map((p) => p.wasm));
  for (const { mod, envelope, blobs } of made) {
    envelopes.push(await writeEnvelope(dir, mod.manifest.id, envelope, blobs, target));
    // (Text search can't read a part, so only its glue is scanned: a part's imports are the glue's to answer.)
    for (const bytes of blobs.values()) if (!wasm.has(bytes)) texts.push(new TextDecoder().decode(bytes));
  }
  return { envelopes, texts, ...(wantsParts ? { parts: { modules: parts.used.map((p) => ({ id: p.id, kernels: p.kernels, wasm: p.wasm.length, glue: p.glue.length })), skipped: parts.skipped, loaderRuns } } : {}) };
}

function cmake(engineRoot: string, build: string, name: string, wasm: boolean): void {
  const privateDir = process.env["KEEL_PRIVATE_DIR"];
  const configure = ["-S", join(engineRoot, "native"), "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", ...(privateDir ? [`-DKEEL_PRIVATE_DIR=${privateDir}`] : [])];
  if (wasm) execFileSync("emcmake", ["cmake", ...configure], { stdio: "pipe" });
  else execFileSync("cmake", configure, { stdio: "pipe" });
  execFileSync("cmake", ["--build", build, "--target", name], { stdio: "pipe" });
}

function findBuilt(dir: string, want: (name: string) => boolean): string | null {
  for (const name of readdirSync(dir).sort()) {
    if (name === "CMakeFiles" || name === "_deps") continue;
    const at = join(dir, name);
    if (statSync(at).isDirectory()) { const hit = findBuilt(at, want); if (hit) return hit; }
    else if (want(name)) return at;
  }
  return null;
}

async function buildNative(dir: string, options: TargetBuildOptions, target: TargetProfile, wasm: boolean): Promise<{ envelopes: TargetReport["envelopes"]; texts: string[] }> {
  const name = options.native!;
  const build = options.buildDir ?? join(dir, ".build");
  cmake(options.engineRoot, build, name, wasm);
  const parts: PartInput[] = [];
  const texts: string[] = [];
  if (wasm) {
    const code = findBuilt(build, (n) => n === `${name}.wasm`), loader = findBuilt(build, (n) => n === `${name}.mjs` || n === `${name}.js`);
    if (!code || !loader) throw new EngineError("TGT304", `${name} built no .wasm with a loader`);
    writeFileSync(join(dir, basename(code)), readFileSync(code));
    writeFileSync(join(dir, basename(loader)), readFileSync(loader));
    parts.push({ form: "wasm", bytes: new Uint8Array(readFileSync(code)), source: "cmake" }, { form: "assets", name: "loader", bytes: new Uint8Array(readFileSync(loader)), source: "cmake" });
    texts.push(readFileSync(loader, "utf8"), readFileSync(code).toString("latin1"));
  } else {
    const program = findBuilt(build, (n) => n === name || n === `${name}.exe`);
    if (!program) throw new EngineError("TGT304", `${name} built no program`);
    writeFileSync(join(dir, basename(program)), readFileSync(program), { mode: 0o755 });
    parts.push({ form: "native", name: `${process.platform}-${process.arch}`, bytes: new Uint8Array(readFileSync(program)), source: "cmake" });
    texts.push(readFileSync(program).toString("latin1"));
  }
  const { envelope, blobs } = await makeEnvelope({ id: `native/${name}`, version: "0.0.0", contract: { exports: [], vectors: null }, parts });
  return { envelopes: [await writeEnvelope(dir, envelope.id, envelope, blobs, target)], texts };
}

async function packAhead(dir: string, options: TargetBuildOptions, target: TargetProfile): Promise<TargetReport["envelopes"]> {
  if (!(target.prepare ?? []).some((line) => /generate:\s*build/.test(line))) return [];
  if (!options.generateTool) {
    // A shipped game with nothing to read generates at run time: fine for a dev build, not for a release.
    if (!options.dev) throw new EngineError("TGT305", `${target.id} has build paths and no pack tool: pass the generate tool`);
    console.warn(`keel build: ${target.id} has build paths and no pack, so they generate live`);
    return [];
  }
  const file = join(dir, "generated.pack");
  if (options.pack) copyFileSync(options.pack, file);
  else execFileSync(options.generateTool, ["pack", "--target", join(dir, "target.json"), "--out", file], { stdio: "pipe" });
  // What ships is held to the profile, however the pack got here.
  try {
    execFileSync(options.generateTool, ["check-pack", "--target", join(dir, "target.json"), "--pack", file], { stdio: "pipe" });
  } catch (error) {
    const said = String((error as { stderr?: unknown }).stderr ?? error);
    if (!options.dev) throw new EngineError("TGT305", said.trim());
    console.warn(`keel build: ${said.trim()}`);
  }
  const { envelope, blobs } = await makeEnvelope({ id: `generated/${target.id}`, version: "0.0.0", contract: { exports: [], vectors: null }, parts: [{ form: "assets", name: "pack", bytes: new Uint8Array(readFileSync(file)), source: "keel_generate_tool" }] });
  const one = await writeEnvelope(dir, envelope.id, envelope, blobs, { ...target, forms: ["assets"] });
  return [one];
}

/** One target's build. The output folder is replaced, so a build holds only what it made. */
export async function buildForTarget(options: TargetBuildOptions): Promise<TargetBuild> {
  const target = overlaid(options.target, options.overlay);
  if (target.route !== "offchain") throw new EngineError("TGT303", `${target.id} goes through the on-chain commands`);
  const name = options.native ?? options.game ?? "";
  if (target.builder === "none" || MOLTEN_BUILDERS.includes(target.builder)) throw new EngineError("TGT304", target.builder === "none" ? target.id : `${target.id}: molten build --target ${target.id}`);
  if (!name) throw new EngineError("TGT304", `${target.id}: name a game, or pass --native <cmake target>`);
  const dir = join(options.out, "targets", target.id, safeName(name));
  rmSync(dir, { recursive: true, force: true });
  mkdirSync(dir, { recursive: true });
  writeFileSync(join(dir, "target.json"), `${JSON.stringify(target, null, 2)}\n`);
  const built = options.native
    ? await buildNative(dir, options, target, target.forms[0] === "wasm")
    : await buildDocument(dir, options, target);
  const carried = (built as { parts?: WebPartsReport }).parts;
  const envelopes = [...built.envelopes, ...await packAhead(dir, options, target)];
  if (!options.buildDir) rmSync(join(dir, ".build"), { recursive: true, force: true });
  const files = measure(dir);
  const sum = (key: "bytes" | "gzip" | "brotli") => files.reduce((n, f) => n + f[key], 0);
  const report: TargetReport = {
    schema: "keel-target-build@1", target: target.id, route: "offchain", publishable: false, builder: target.builder, name, generate: target.generate,
    files, totals: { bytes: sum("bytes"), gzip: sum("gzip"), brotli: sum("brotli") }, envelopes, reaches: reachesOf(built.texts), ...(carried ? { parts: carried } : {}),
  };
  writeFileSync(join(dir, "target-report.json"), `${JSON.stringify(report, null, 2)}\n`);
  return { dir, report };
}
