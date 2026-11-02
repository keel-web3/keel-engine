// One catalog of envelope, generation and target errors, shared with the C++ engine: this list and native/generate/src/errors.inc must say
// the same thing, and recipes/test/targets.test.ts holds them to it. Browser-safe.

export interface EngineErrorRow { readonly code: string; readonly why: string; readonly fix: string }

export const ENGINE_ERRORS: readonly EngineErrorRow[] = [
  { code: "ENV101", why: "Not a KEEL envelope.", fix: "Give a keel-envelope@1 manifest." },
  { code: "ENV102", why: "An envelope needs at least one part.", fix: "Add a js, wasm, native or assets part." },
  { code: "ENV103", why: "A part's bytes do not hash to the digest its envelope names.", fix: "Rebuild the part, or get it from a source you trust. It is never run." },
  { code: "ENV104", why: "This form can't run on this target.", fix: "Build the form the target's profile lists, or pick another target." },
  { code: "ENV105", why: "The envelope file is malformed.", fix: "Write it again with encodeEnvelope or `keel_generate_tool envelope`." },
  { code: "ENV106", why: "A stripped envelope must keep its id, version and contract.", fix: "Strip with stripEnvelope, which changes only the parts." },
  { code: "ENV107", why: "The envelope names a part whose bytes are missing.", fix: "Pass every part's bytes, or strip the envelope to what you have." },
  { code: "ENV108", why: "Every part needs an entry in sources.", fix: "Add the digest of what built it." },
  { code: "ENV109", why: "A kernels part runs over its module's JavaScript, and that or its glue is missing.", fix: "Keep the js main and wasm-glue parts, or strip the wasm form." },
  { code: "GEN201", why: "This isn't a path.", fix: "Write thing(type: oak, seed: 7).part[2].art.level[low]." },
  { code: "GEN202", why: "Nothing generates this path.", fix: "Add a source for the thing, or fix the name." },
  { code: "GEN203", why: "This prepare line can't be read.", fix: "Write `<path> generate: first_run [pool] [pool: bytes] [texture: exact]`." },
  { code: "GEN204", why: "Two prepare lines pick the same path.", fix: "Keep one of them." },
  { code: "GEN205", why: "An open seed can't be built ahead.", fix: "Pin the seed or a range, or use first_run or live." },
  { code: "GEN206", why: "The shipped pack is malformed.", fix: "Build it again with `keel_generate_tool pack`." },
  { code: "GEN207", why: "Not a generation mode.", fix: "Use live, on_load, first_run or build." },
  { code: "GEN208", why: "The engine can't reach this fix path.", fix: "Use `whole` or `fix` in Molten for rules, sound and game. Only `anim` and `camera` fixes reach the engine." },
  { code: "GEN209", why: "This fix line can't be read.", fix: "Write `<path> key: value` or `<path> = name(key: value)`." },
  { code: "GEN210", why: "A file level's bytes don't match its digest.", fix: "Check the file in, then update the digest in the level table." },
  { code: "GEN211", why: "This file can't be read as a level.", fix: "Use a .glb with triangle meshes and no compression." },
  { code: "GEN212", why: "This level has no source.", fix: "Add `file` or `derive`. `derive` fills gaps." },
  { code: "GEN213", why: "This derive can't run.", fix: "Name a level it can read, with a view, size and colour count in range." },
  { code: "TGT301", why: "No such target.", fix: "Use a profile in recipes/targets." },
  { code: "TGT302", why: "The target profile is malformed.", fix: "Match the fields in recipes/targets/README.md." },
  { code: "TGT303", why: "An off-chain build can't enter the publish path.", fix: "Rebuild through the on-chain route: --target onchain." },
  { code: "TGT304", why: "This target has no builder yet.", fix: "Its builder comes with Molten or Sprint 8." },
  { code: "TGT306", why: "This target is locked until its private pack is here.", fix: "Set KEEL_TARGET_PACKS or KEEL_PRIVATE_DIR to where the pack is." },
  { code: "TGT305", why: "A release build's pack lacks a `build` path.", fix: "Build the pack from this target with `keel_generate_tool pack`, or use --dev to let it generate live." },
];

/** Every refusal here has a stable code, one line of why, and a fix. */
export class EngineError extends Error {
  readonly code: string;
  readonly why: string;
  readonly fix: string;
  readonly detail: string;
  constructor(code: string, detail = "") {
    const row = ENGINE_ERRORS.find((e) => e.code === code);
    const why = row?.why ?? "An error with no catalog entry.", fix = row?.fix ?? "Add it to engine-errors.ts.";
    super(`${code} ${why}${detail ? ` (${detail})` : ""} Fix: ${fix}`);
    this.name = "EngineError";
    this.code = code;
    this.why = why;
    this.fix = fix;
    this.detail = detail;
  }
  toJSON(): Record<string, string> { return { code: this.code, why: this.why, fix: this.fix, detail: this.detail }; }
}
