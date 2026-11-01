// Each C++ library is one TS module. Says so or fails:
//
//   node tools/check-native-modules.mjs [build-dir]
//
//   manifest  native/keel/manifest/<module>.json has the TS id, and parts, or `why` it has none
//   deps      CMake's DEPS equal the manifest's, each is in that module's `needs` in packages/<module>/src/module.ts, and every need
//             that has a library is linked. A need with no library yet is printed as owed.
//   link      with a build dir: every undefined symbol of libkeel_<module>.a resolves inside the module and its deps
//   alone     a module with parts names the function and the vector that build one part alone, and that vector exists
//   types     no two public headers define a type of one name in one namespace: the linker keeps one and memory goes bad, with no error
//
// A module with no packages/<module>/src/module.ts, or an error code in the output, fails: a check that can't run isn't a pass.
// The one exception is a public module whose TS lives in keel-modules: its manifest's `source` names the file, that file's sha256
// must be pinned in vectors/keel-modules.json, and `source.needs` stands for the module.ts line. With that repo beside this one
// (KEEL_MODULES_DIR, or a keel-modules folder above) the file's keel.module.json must give the same id and license MIT.

import { execFileSync } from "node:child_process";
import { existsSync, readFileSync, readdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const build = process.argv[2];
const problems = [];
const fail = (code, module, why, fix) => problems.push(`${code} ${module}: ${why} Fix: ${fix}`);

const cmake = readFileSync(join(ROOT, "native/keel/CMakeLists.txt"), "utf8");
const declared = new Map([...cmake.matchAll(/^keel_module\(([\w-]+)(?: DEPS ([\w -]+))?\)/gm)].map((m) => [m[1], (m[2] ?? "").split(" ").filter(Boolean)]));
const files = new Set(readdirSync(join(ROOT, "native/keel/manifest")).map((f) => f.replace(".json", "")));
for (const f of files) if (!declared.has(f)) fail("KM001", f, "a manifest with no library.", "add keel_module or remove the manifest.");

const pins = JSON.parse(readFileSync(join(ROOT, "vectors/keel-modules.json"), "utf8")).files;
const modulesRepo = (() => {
  if (process.env.KEEL_MODULES_DIR) return process.env.KEEL_MODULES_DIR;
  for (let at = ROOT; ; at = dirname(at)) {
    if (existsSync(join(at, "keel-modules/modules"))) return join(at, "keel-modules");
    if (dirname(at) === at) return null;
  }
})();

const hostMath = new Set();
for (const [name, deps] of declared) {
  if (!files.has(name)) { fail("KM002", name, "no manifest.", `add native/keel/manifest/${name}.json.`); continue; }
  const manifest = JSON.parse(readFileSync(join(ROOT, "native/keel/manifest", `${name}.json`), "utf8"));
  if (manifest.hostMath) hostMath.add(name);
  const tsPath = join(ROOT, "packages", name, "src/module.ts");
  let needs;
  if (manifest.source) {
    if (!pins[manifest.source.file]) { fail("KM013", name, `${manifest.source.file} isn't pinned.`, "add it to vectors/keel-modules.json."); continue; }
    const meta = modulesRepo ? join(modulesRepo, dirname(dirname(manifest.source.file)), "keel.module.json") : null;
    if (meta && existsSync(meta)) {
      const info = JSON.parse(readFileSync(meta, "utf8"));
      if (`keel/${info.id}` !== manifest.id || info.license !== "MIT") fail("KM013", name, `keel.module.json says ${info.id}, ${info.license}.`, "the id must match and the license be MIT.");
    }
    needs = manifest.source.needs;
  } else {
    if (!existsSync(tsPath)) { fail("KM003", name, "no TS module of that name.", "name the library after its package."); continue; }
    const ts = readFileSync(tsPath, "utf8");
    if (!ts.includes(`"${manifest.id}"`)) fail("KM004", name, `TS module doesn't declare ${manifest.id}.`, "copy the id from module.ts.");
    needs = [...(ts.match(/needs:\s*\[([^\]]*)\]/)?.[1] ?? "").matchAll(/"keel\/([\w-]+)@/g)].map((m) => m[1]);
  }
  if ([...deps].sort().join() !== [...manifest.deps].sort().join()) fail("KM005", name, `CMake says [${deps}], the manifest [${manifest.deps}].`, "make them equal.");
  for (const d of deps) if (!needs.includes(d) && !(d === "core" && manifest.hostMath)) fail("KM006", name, `links ${d}, not in its needs [${needs}].`, "drop the dependency, or change the TS module first.");
  for (const n of needs) if (declared.has(n) && !deps.includes(n)) fail("KM011", name, `needs ${n}, which has a library, and doesn't link it.`, "add it to DEPS.");
  const owed = needs.filter((n) => !declared.has(n));
  if (owed.length) console.log(`${name}: needs with no C++ library yet: ${owed.join(", ")}`);
  if (manifest.parts === null && !manifest.why) fail("KM007", name, "no parts and no reason.", "add parts, or `why`.");
  if (manifest.parts) {
    const alone = manifest.parts.alone;
    if (!alone?.function || !alone?.vector) fail("KM008", name, "parts, but no way to build one alone.", "add parts.alone.");
    else if (!readdirSync(join(ROOT, "vectors/suites")).some((f) => readFileSync(join(ROOT, "vectors/suites", f), "utf8").includes(`\n${alone.vector} `))) fail("KM009", name, `no vector ${alone.vector}.`, "add it to vectors/tools/generate.ts.");
  }
}

if (build) {
  const lib = (n) => join(build, "keel", `libkeel_${n}.a`);
  const symbols = (n, flag) => new Set(execFileSync("nm", ["-g", flag, lib(n)], { encoding: "utf8", maxBuffer: 1 << 28 }).split("\n").filter((l) => l && !l.endsWith(":")).map((l) => l.trim().split(/\s+/).pop()));
  const reach = (n, seen = new Set()) => { if (!seen.has(n)) { seen.add(n); for (const d of declared.get(n)) reach(d, seen); } return seen; };
  const defined = new Map([...declared.keys()].map((n) => [n, symbols(n, "--defined-only")]));
  for (const name of declared.keys()) {
    const inside = new Set([...reach(name)].flatMap((n) => [...defined.get(n)]));
    const other = [...declared.keys()].filter((n) => !reach(name).has(n));
    for (const sym of symbols(name, "-u")) {
      const owner = other.find((n) => defined.get(n).has(sym));
      // (hostMath: what the TS has from its JS host, core's maths and nothing else of core.)
      if (hostMath.has(name) && defined.get("core").has(sym) && !/keel6jsmath|keel6dhypot/.test(sym)) { fail("KM012", name, `takes ${sym} from core, past the host maths its manifest allows.`, "use only keel::jsmath and dhypot, or change the TS module's needs."); break; }
      if (owner && !inside.has(sym)) { fail("KM010", name, `reaches ${owner} (${sym}) without declaring it.`, "add the dependency or remove the call."); break; }
    }
  }
}

// Two headers defining keel::Solid compile and link. Each library is then built against its own, and templates over it are merged.
const typeHome = new Map();
for (const file of readdirSync(join(ROOT, "native/keel/include/keel"))) {
  if (!file.endsWith(".hpp")) continue;
  const text = readFileSync(join(ROOT, "native/keel/include/keel", file), "utf8")
    .replace(/R"(\w*)\([\s\S]*?\)\1"/g, '""').replace(/\/\*[\s\S]*?\*\//g, "").replace(/\/\/.*/g, "").replace(/"(?:\\.|[^"\\\n])*"/g, '""').replace(/'(?:\\.|[^'\\])'/g, "''");
  const scope = [];
  for (const m of text.matchAll(/namespace\s*([\w:]*)\s*\{|\{|\}|\b(?:struct|class|enum class|enum)\s+(\w+)\s*(?:final\s*)?(?::[^;{]*)?\{/g)) {
    if (m[0] === "}") { scope.pop(); continue; }
    if (m[0].startsWith("namespace")) { scope.push(m[1] || null); continue; }
    if (m[2] && scope.every((s) => typeof s === "string")) {
      const name = `${scope.join("::")}::${m[2]}`;
      if (typeHome.has(name) && typeHome.get(name) !== file) fail("KM014", file, `defines ${name}, and so does ${typeHome.get(name)}.`, "rename one, or include the other.");
      typeHome.set(name, file);
    }
    scope.push(false);
  }
}

for (const p of problems) console.error(p);
console.log(`native modules: ${declared.size} modules, link check ${build ? "run" : "NOT run"}, ${problems.length} problems`);
process.exit(problems.length ? 1 : 0);
