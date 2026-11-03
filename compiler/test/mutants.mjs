// A test must fail before the fix. This builds the compiler once for each code with that code silenced,
// and that code's fixtures must then fail. A code that survives has a test that proves nothing.
// Usage: node compiler/test/mutants.mjs [--fast-only] [--plants='what|what'] [--skip-codes] [--numbers] [--skip-melt-self]
import { execFileSync, spawnSync } from 'node:child_process'
import { mkdirSync, readdirSync, rmSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const compiler = resolve(here, '..')
const dir = join(compiler, 'build/mutants')
rmSync(dir, { recursive: true, force: true })
mkdirSync(join(dir, 'obj'), { recursive: true })
const flags = ['-std=c++20', '-O0']
const sources = readdirSync(join(compiler, 'src')).filter((f) => f.endsWith('.cpp'))
for (const file of sources) {
  if (file === 'diag.cpp') continue
  execFileSync('clang++', [...flags, '-c', join(compiler, 'src', file), '-o', join(dir, 'obj', `${file}.o`)])
}
const objects = sources.filter((f) => f !== 'diag.cpp').map((f) => join(dir, 'obj', `${f}.o`))
const real = join(compiler, 'build/molten')
const codes = JSON.parse(execFileSync(real, ['codes', '--json'], { encoding: 'utf8' })).filter((c) => !c.retired).map((c) => c.code)
let survived = 0
for (const code of process.argv.includes('--skip-codes') ? [] : codes) {
  const exe = join(dir, 'molten')
  execFileSync('clang++', [...flags, `-DMOLTEN_SILENCE=${code}`, join(compiler, 'src/diag.cpp'), ...objects, '-o', exe])
  const run = spawnSync('node', [join(here, 'run.mjs'), '--bin', exe, '--only', code], { encoding: 'utf8' })
  if (run.status === 0) {
    survived += 1
    console.log(`SURVIVED  ${code}`)
  }
}
console.log(`${codes.length - survived} of ${codes.length} silenced codes were caught`)

const numbersPlants = (await import(join(here, 'numbers/plants.mjs'))).default.map(([rule, on, file, find, replace, what]) => [file, find, replace, what, { rule, on }])

// Silencing proves a diagnostic is tested. These break real behaviour, on a copy of one source file.
const planted = [
  ['lower_cpp.cpp', 'if (r.kind == EK::Fold && ((op == "*"', 'if (false && r.kind == EK::Fold && ((op == "*"', 'a * product(...) stops being a chain'],
  ['lower_cpp.cpp', 'if (t->kind == TK::Int && t->is_signed) {\n      const char* fn', 'if (false) {\n      const char* fn', 'signed arithmetic stops wrapping safely'],
  ['lower_cpp.cpp', 'std::string source = base_name(project_.files[module_.file].path);', 'std::string source = project_.files[module_.file].path;', 'output depends on where the source sits'],
  ['runtime_header.cpp', 'return a + t * (b - a);', 'return (1 - t) * a + t * b;', 'mix changes form, and so its bits'],
  ['runtime_header.cpp', 'return T(U(a) + U(b));', 'return T(a + b);', 'add overflows as C++ signed'],
  ['runtime_header.cpp', 'double whole = std::trunc(x);', 'double whole = std::floor(x + 0.5);', 'conversion rounds instead of truncating'],
  ['check_stmt.cpp', 'if (fact != path && fact.rfind(path + ".", 0) != 0) kept.push_back(fact);', 'kept.push_back(fact);', 'a write keeps stale none checks'],
  ['check_decl.cpp', 'if (e->kind == EK::Name && e->text == s.a->text) return;', '', 'rule fly looks like a copy'],
  ['reach.cpp', 'if (d.entry_tag ? tagged : under) {', 'if (true) {', 'a gun alone builds every part'],
  ['reach.cpp', 'if (s.kind == SK::Lose) decl(*s.wear);', '', 'a lose loses its model'],
  ['reach.cpp', 'out_.partial.insert(d.entry_kind);', '', 'a rule alone builds the kind'],
  ['runtime_header.cpp', 'std::stable_sort(out.begin(), out.end(), [](const Part& a, const Part& b) { return a.number < b.number; });', '', 'parts lose their numbering'],
  ['lower_cpp.cpp', 'for (DeclP& m : kind.members) {\n      if (only && !kept(*m)) continue;', 'for (DeclP& m : kind.members) {', 'a path keeps other rules'],
  ['lower_cpp.cpp', '" = " + as(*wear.value, var->vtype, 0) + ";";', '" = " + column(cpp_name(var->name, false), var->vtype) + ";";', 'lose stops running its wear line'],
  ['runtime_header.cpp', 'if (p.number == number) return p.path;', 'if (p.number == number + 1) return p.path;', 'a hit finds the wrong path'],
  ['check_decl.cpp', 'd.entry_kind = kind_of_recipe(*recipe, d);', '', 'a recipe stops joining its kind'],
  ['types.cpp', 'std::to_string(reinterpret_cast<uintptr_t>(decl))', 'decl->name', 'two modules share one Look'],
  ['lower_cpp.cpp', '"MOLTEN_TYPE_" + dotless(home_[&d]->name) + "_" + d.name', '"MOLTEN_TYPE_" + d.name', 'the second Look loses its struct'],
  ['runtime_header.cpp', 'std::stable_sort(queue.begin(), queue.end(), [](const auto& a, const auto& b) { return a.first < b.first; });', '', 'sends land as sent, not in key order'],
  ['runtime_header.cpp', 'if (at < rows.size() && keys[rows[at]] == sent.first) land(rows[at], sent.second);', 'if (at < rows.size()) land(rows[at], sent.second);', 'a send to a gone row lands on another'],
  ['runtime_header.cpp', 'ends.erase(std::unique(ends.begin(), ends.end()), ends.end());', '', 'a row ended twice takes another with it'],
  ['lower_wasm.cpp', 'BigInt(x.part_digest_high(i) >>> 0)', 'BigInt(x.part_digest_high(i))', 'a part digest comes back signed'],
  ['melt.cpp', 'if (v.prec < parent || (right && v.prec == parent) || bits', 'if (v.prec < parent || bits', 'melt drops a right-hand pair of brackets'],
  ['melt.cpp', 'if (a == "flexf" && b == "f32") return "f64";', '', 'melt reads float op 0.5 as a float'],
  ['melt.cpp', 'std::string text = fresh(name);\n    lines_.push_back(indent() + "let " + text + " = " + v.text);\n    names_[name] = {text, old.type};\n  }\n\n  std::vector', 'names_[name] = {old.text, old.type};\n  }\n\n  std::vector', 'melt loses a later value of a local'],
  ['lower_cpp.cpp', 'out += pad(inner_indent + 1) + acc + " = " + body + ";\\n";', 'out += pad(inner_indent + 1) + acc + " = " + acc + ";\\n";', 'a fold stops carrying'],
  ['lower_cpp.cpp', 'return decl_type_name(*e.type->decl) + "::none";', 'return "std::nullopt";', 'an enum member none reads as no value'],
  ['check_expr.cpp', 'if (has_none_member(want)) {', 'if (false) {', 'none stops naming a member'],
  ['melt.cpp', 'if ((writes_at(t_, k) || bumped) && std::find(carried.begin(), carried.end(), w.text) == carried.end()) carried.push_back(w.text);', 'if (carried.empty() && (writes_at(t_, k) || bumped)) carried.push_back(w.text);', 'melt loses a value a turn changes'],
  ['melt.cpp', 'count_type + "(ceil(" + limit.text + "))";', 'count_type + "(" + limit.text + ")";', 'melt cuts a fractional limit short'],
  ['run_header.cpp', 'void real(double x) { word(std::bit_cast<uint64_t>(x)); }', 'void real(double x) { word(uint64_t(x)); }', 'the digest reads a real as a whole number'],
  ['run_header.cpp', 'v.d.word(uint64_t(g.w.tick));', '', 'the digest forgets the tick'],
  ['tools.cpp', 'if (replay.str("source") == slice.source && !replay.str("digest").empty() && replay.str("digest") != v.ran.done.str("digest")) {', 'if (false) {', 'replay stops holding a run to its digest'],
  ['tools_see.cpp', 'if (a_run.snapshots[i].str("digest") != b_run.snapshots[i].str("digest")) {', 'if (i + 1 == n && a_run.snapshots[i].str("digest") != b_run.snapshots[i].str("digest")) {', 'diff reports the last frame, not the first'],
  ['tools_see.cpp', 'if (prefix.empty() && inputs.count(f.first) != 0) continue;', '', 'see maps a row by what it was given'],
  ['tools_ask.cpp', 'std::stable_sort(these.begin(), these.end(), [](const Piece* x, const Piece* y) { return x->rank < y->rank; });', '', 'fit stops ranking'],
  ['tools_ask.cpp', 'if (holder.kind == DK::Join && !f.value && parent == owner && f.name == target.name) {', 'if (false) {', 'impact misses a join shorthand'],
  ['tools_ask.cpp', 'if (hit && through != nullptr && d.kind == DK::Let) through->emplace_back(&d, parent);', '', 'impact stops at a let'],
  ['tools.cpp', 'if (pixels != e.str("pixels")) {', 'if (false) {', 'a replay stops holding art'],
  ['tools_ask.cpp', 'for (size_t i = 0; i < queue.size() && i < 256; i += 1) into.decl(*queue[i]);', '', 'why stops at the first fn'],
  ['check_decl.cpp', 'if (integers && real(e->type)) {', 'if (false) {', 'a level 2 shader takes real numbers'],
  ['check_expr.cpp', 'return is_int(joined) ? t_.num() : joined;', 'return joined;', '/ stops being real division'],
  ['lower_c.cpp', '"  if (ends_" + n + " != 0) {', '"  if (0 && ends_" + n + " != 0) {', 'a cut never ends a row'],
  ['lower_c.cpp', 'out += "  qo ^= 1;\\n";', 'out += "";', 'a cut never lands a send'],
  ['lower_c.cpp', 'return by > 0 ? "(" + type + ")((uint16_t)(" + expr(x) + ") << " + std::to_string(by)', 'return by > 0 ? "(" + type + ")((uint16_t)(" + expr(x) + ") << " + std::to_string(by + 1)', 'q8 of q4 scales wrong in C'],
  ['runtime_header.cpp', '(int32_t(a) * int32_t(b)) >> frac', '(int32_t(a) * int32_t(b)) / (1 << frac)', 'a q8 product truncates'],
  ['target.cpp', 'm->name != "stubs"', 'true', 'stubs pull the game into a cut'],
  ['class_tiles.cpp', 'if (saves <= 0) continue;', '', 'a lowering that saves nothing counts'],
  ['class_tiles.cpp', 'if (hit == palettes.end()) palettes.push_back(s.palette);', 'palettes.push_back(s.palette);', 'sheets stop sharing palettes'],
  ['tools_ask.cpp', 'if (depth <= 0) return v;', '', 'why ignores --depth'],
  // Numbers. Each names the rule whose vectors have to catch it, and the backends they run on.
  ...numbersPlants,
]
const { readFileSync, writeFileSync } = await import('node:fs')
execFileSync('clang++', [...flags, '-c', join(compiler, 'src/diag.cpp'), '-o', join(dir, 'obj/diag.cpp.o')])
let missed = 0
const fastOnly = process.argv.includes('--fast-only')  // For a machine with no emcc.
const pick = process.argv.find((a) => a.startsWith('--plants='))?.slice(9).split('|')
for (const [file, find, replace, what, numbers] of planted) {
  if (pick && !pick.includes(what)) continue
  if (process.argv.includes('--numbers') && !numbers) continue
  const text = readFileSync(join(compiler, 'src', file), 'utf8')
  if (!text.includes(find)) {
    missed += 1
    console.log(`STALE  ${what}: the planted text is gone`)
    continue
  }
  const copy = join(dir, file)
  writeFileSync(copy, text.replace(find, replace))
  const exe = join(dir, 'planted')
  const others = sources.filter((f) => f !== file).map((f) => join(dir, 'obj', `${f}.o`))
  execFileSync('clang++', [...flags, `-I${join(compiler, 'src')}`, copy, ...others, '-o', exe])
  if (numbers) {
    const held = spawnSync('node', [join(here, 'numbers/run.mjs'), '--bin', exe, '--only', numbers.rule, '--on', numbers.on, '--out', join(dir, 'numbers')], { encoding: 'utf8' })
    if (held.status === 0) {
      missed += 1
      console.log(`SURVIVED  ${numbers.rule}: ${what}`)
    } else console.log(`caught  ${numbers.rule}: ${what}\n        ${(held.stdout.split('\n').find((l) => l.startsWith('FAIL')) ?? '').slice(0, 110)}`)
    continue
  }
  // Most plants fall to the fast tests. Those that don't go to the evidence too, which needs emcc.
  let run = spawnSync('node', [join(here, 'run.mjs'), '--bin', exe, '--fast'], { encoding: 'utf8' })
  if (run.status === 0 && fastOnly) {
    console.log(`NEEDS-EVIDENCE  ${what}`)
    continue
  }
  if (run.status === 0) run = spawnSync('node', [join(here, 'run.mjs'), '--bin', exe], { encoding: 'utf8' })
  if (run.status === 0) {
    missed += 1
    console.log(`SURVIVED  ${what}`)
  } else {
    const first = run.stdout.split('\n').find((l) => l.startsWith('FAIL')) ?? ''
    console.log(`caught  ${what}\n        ${first.slice(0, 110)}`)
  }
}
// melt's own check, with each number rule off in turn.
let selfFailed = 0
if (!process.argv.includes('--skip-melt-self') && !pick) {
  const self = spawnSync('node', [join(here, 'melt/self.mjs')], { encoding: 'utf8' })
  console.log(self.stdout)
  selfFailed = self.status === 0 ? 0 : 1
}
rmSync(dir, { recursive: true, force: true })
process.exit(survived + missed + selfFailed === 0 ? 0 : 1)
