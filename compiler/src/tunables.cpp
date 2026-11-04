#include "tunables.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>

#include "format.hpp"
#include "json.hpp"
#include "types.hpp"

namespace molten {

namespace fs = std::filesystem;

namespace {

bool is_number_const(const Decl& d) {
  return d.kind == DK::Const && !d.stub && d.value && d.vtype != nullptr && (d.vtype->kind == TK::Int || d.vtype->kind == TK::Float);
}

// `anim walk { frames: 8 }` makes walk_frames and walk_views: counts the art is cut by, not numbers the source wrote.
std::set<std::string> anim_counts(const Module& m) {
  std::set<std::string> out;
  for (const DeclP& d : m.decls) {
    if (d->kind != DK::Anim) continue;
    out.insert(d->name + "_frames");
    out.insert(d->name + "_views");
  }
  return out;
}

// The source's value as a number, when it's one written out: `600`, `-3`, `0x1f`, `0.0625`.
std::string written_number(const Expr& e) {
  if (e.kind == EK::Int || e.kind == EK::Float) return e.text;
  if (e.kind == EK::Paren) return written_number(*e.kids[0]);
  if (e.kind == EK::Unary && e.text == "-") {
    std::string inner = written_number(*e.kids[0]);
    return inner.empty() || inner[0] == '-' ? "" : "-" + inner;
  }
  return "";
}

double literal_double(const std::string& text) {
  if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) return double(std::strtoull(text.c_str(), nullptr, 16));
  return std::strtod(text.c_str(), nullptr);
}

// What a const holds, worked out from literals and the consts it reads. False when it calls something.
bool value_of(const Expr& e, double& out, int depth) {
  if (depth > 16) return false;
  switch (e.kind) {
    case EK::Int:
    case EK::Float:
      out = literal_double(e.text);
      return true;
    case EK::Paren:
      return value_of(*e.kids[0], out, depth + 1);
    case EK::Unary:
      if (e.text != "-" || !value_of(*e.kids[0], out, depth + 1)) return false;
      out = -out;
      return true;
    case EK::Name:
    case EK::Field:
      if (e.ref == Ref::Builtin && e.text == "TICK") return out = 120, true;
      if (e.ref != Ref::Const || e.decl == nullptr || !e.decl->value) return false;
      return value_of(*e.decl->value, out, depth + 1);
    case EK::Binary: {
      double a = 0, b = 0;
      if (!value_of(*e.kids[0], a, depth + 1) || !value_of(*e.kids[1], b, depth + 1)) return false;
      if (e.text == "+") out = a + b;
      else if (e.text == "-") out = a - b;
      else if (e.text == "*") out = a * b;
      else if (e.text == "/") out = a / b;
      else return false;
      return std::isfinite(out);
    }
    default:
      return false;
  }
}

// The shortest spelling that reads back as the same double.
std::string shortest(double v) {
  char text[40];
  if (v == std::floor(v) && std::fabs(v) < 1e17) {
    std::snprintf(text, sizeof text, "%.0f", v);
    return text;
  }
  for (int digits = 1; digits <= 17; digits += 1) {
    std::snprintf(text, sizeof text, "%.*g", digits, v);
    if (std::strtod(text, nullptr) == v) break;
  }
  std::string out = text;
  // JSON has no leading `+` in exponents and no bare `.5`; %g gives neither, but it can give `1e+20`.
  size_t plus = out.find("e+");
  if (plus != std::string::npos) out.erase(plus + 1, 1);
  return out;
}

std::string kind_of(const Type* t) {
  if (t->kind == TK::Float) return t->rank == 1 ? "s" : "f";
  return t->frac > 0 ? "x" : "i";
}

std::string magnitude(Exact v) { return exact_text(v < 0 ? -v : v); }

std::string cpp_text(const std::string& s) { return json_string(s); }

// Where a const is, from the entry's folder: the editor writes a value back there.
std::string file_of(const Project& project, const Decl& d, const std::string& entry) {
  std::string path = project.files[size_t(d.span.file)].path;
  std::error_code ec;
  fs::path from = fs::absolute(fs::path(entry), ec).parent_path();
  fs::path rel = fs::absolute(path, ec).lexically_relative(from);
  return rel.empty() ? path : rel.generic_string();
}

}  // namespace

TunePlan plan_tunables(const Project& project) {
  TunePlan plan;
  std::vector<const Decl*> consts;
  for (const auto& m : project.modules) {
    std::set<std::string> anims = anim_counts(*m);
    for (const DeclP& d : m->decls) {
      if (d->kind == DK::Const && !d->stub) consts.push_back(d.get());
      if (!is_number_const(*d)) continue;
      if (anims.count(d->name) != 0) plan.fixed[d.get()] = "it's an animation's count, which cuts the art";
      else if (project.folded_consts.count(d.get()) != 0) plan.fixed[d.get()] = "the compiler worked a range, a proof or a check out from its value";
      else plan.tunable.insert(d.get());
    }
  }
  // A const that reads a tunable, through consts and fns, is worked out again when one changes.
  std::map<const Decl*, int> state;  // 1 working, 2 reaches one, 3 doesn't
  std::function<bool(const Decl*)> reaches = [&](const Decl* d) {
    int& s = state[d];
    if (s == 1) return false;
    if (s >= 2) return s == 2;
    s = 1;
    bool hit = plan.tunable.count(d) != 0;
    for (const Decl* read : d->reads) hit = reaches(read) || hit;
    state[d] = hit ? 2 : 3;
    return hit;
  };
  for (const Decl* d : consts) {
    if (reaches(d)) plan.retuned.insert(d);
  }
  return plan;
}

std::vector<TuneItem> tune_items(const Project& project, const TunePlan& plan, const std::vector<Module*>& order, const std::set<const Decl*>& lowered) {
  (void)project;
  std::vector<TuneItem> out;
  for (const Module* m : order) {
    for (const DeclP& d : m->decls) {
      if (lowered.count(d.get()) == 0) continue;
      auto fixed = plan.fixed.find(d.get());
      if (plan.tunable.count(d.get()) == 0 && fixed == plan.fixed.end()) continue;
      out.push_back({d.get(), m, m->name + "." + d->name, fixed == plan.fixed.end() ? "" : fixed->second});
    }
  }
  return out;
}

std::string tunables_json(const Project& project, const std::vector<TuneItem>& items, const std::string& entry, const std::string& source) {
  std::string out = "{\n  \"schema\": \"molten-tunables@1\",\n  \"entry\": " + json_string(base_name(entry)) + ",\n  \"source\": " + json_string(source) + ",\n  \"tunables\": [";
  bool first = true;
  for (const TuneItem& t : items) {
    if (!t.why.empty()) continue;
    const Decl& d = *t.decl;
    const Type* type = d.vtype;
    std::string value = "null";
    double v = 0;
    if (type->kind == TK::Int && type->frac == 0) {
      if (value_of(*d.value, v, 0) && v == std::floor(v) && std::fabs(v) < 9007199254740992.0) value = shortest(v);
    } else if (value_of(*d.value, v, 0)) {
      value = shortest(type->kind == TK::Float && type->rank == 1 ? double(float(v)) : v);
    }
    std::string range = "null";
    if (type->kind == TK::Int) {
      Bounds b = bounds_of(type);
      range = "{\"low\": " + number_text(b.lo, type->frac) + ", \"high\": " + number_text(b.hi, type->frac) + ", \"from\": \"" + (type->ranged ? "declared" : "proven") + "\"}";
    }
    out += std::string(first ? "\n" : ",\n") + "    {\"name\": " + json_string(d.name) + ", \"module\": " + json_string(t.module->name) + ", \"key\": " + json_string(t.key) +
           ", \"type\": " + json_string(type->name) + ", \"file\": " + json_string(file_of(project, d, entry)) + ", \"line\": " + std::to_string(d.span.line) +
           ", \"value\": " + value + ", \"written\": " + json_string(format_expr(*d.value)) + ", \"range\": " + range + "}";
    first = false;
  }
  return out + (first ? "" : "\n  ") + "]\n}\n";
}

namespace {

// The part of molten_tune.hpp that's the same for every game: what a value is, how one is read and checked, and the kept ones.
const char* const kTuneRuntime = R"TUNE(// molten_tune.hpp: this play build's tunables. Written by the molten tools. Do not edit.
// `v NAME VALUE` on the editor link comes to keel_tune in molten_tune_link.hpp: the value is checked against the const's type
// and range, then kept. keel_tune_apply() puts what's kept in place and works out again each const that reads one, so a fresh
// start plays with it from tick 0, as a rebuild with that value would. A shipping build has none of this.
#pragma once
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <type_traits>

namespace mol_tune {

struct Spec {
  const char* key;      // module.NAME
  const char* name;
  const char* type;     // As the source says it.
  char kind;            // 'i' whole, 'x' fixed point, 'f' f64 or num, 's' f32
  int frac;
  bool lo_neg;          // Whole and fixed point: the lowest and highest raw values, as a sign and a size.
  unsigned long long lo;
  bool hi_neg;
  unsigned long long hi;
  const char* span;     // lo..hi as numbers, or null for a real
  bool declared;        // The range is the type's own `in lo..hi`.
  const char* written;  // The source's value when it's written as a number, or null.
  const char* fixed;    // Why it can't be tuned, or null.
};

struct Value {
  bool neg = false;
  unsigned long long mag = 0;  // Whole and fixed point: the raw value, as a sign and a size.
  double real = 0;
  bool operator==(const Value& o) const { return neg == o.neg && mag == o.mag && real == o.real; }
};

struct Kept {
  Value value;
  std::string said;  // As the editor sent it, for the tape.
};

inline std::map<std::string, Kept>& kept() {
  static std::map<std::string, Kept> table;
  return table;
}

// The kept value of a tunable, or what the source says.
template <class T> inline T pick(const char* key, T otherwise) {
  const auto& table = kept();
  auto it = table.find(key);
  if (it == table.end()) return otherwise;
  const Value& v = it->second.value;
  if constexpr (std::is_floating_point_v<T>) return T(v.real);
  else return T(v.neg ? 0ull - v.mag : v.mag);
}

inline bool less(bool an, unsigned long long a, bool bn, unsigned long long b) {
  an = an && a != 0, bn = bn && b != 0;
  if (an != bn) return an;
  return an ? a > b : a < b;
}

inline bool digit(char c, int base) { return (c >= '0' && c <= '9') || (base == 16 && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))); }

// A value for this const, or why it can't be one.
inline bool read(const Spec& s, const std::string& text, Value& out, std::string& why) {
  const char* c = text.c_str();
  char* end = nullptr;
  out = Value{};
  if (s.kind == 'i') {
    const char* p = c;
    bool neg = *p == '-';
    if (*p == '-' || *p == '+') p += 1;
    int base = p[0] == '0' && (p[1] == 'x' || p[1] == 'X') ? 16 : 10;
    if (base == 16) p += 2;
    if (!digit(*p, base)) return why = "`" + text + "` isn't a whole number, and " + s.type + " holds whole numbers", false;
    errno = 0;
    unsigned long long m = std::strtoull(p, &end, base);
    if (*end != 0) return why = "`" + text + "` isn't a whole number, and " + s.type + " holds whole numbers", false;
    if (errno == ERANGE) return why = "`" + text + "` is past 64 bits", false;
    out.neg = neg && m != 0, out.mag = m;
  } else {
    if (text.empty() || !(digit(c[0], 10) || c[0] == '-' || c[0] == '+' || c[0] == '.')) return why = "`" + text + "` isn't a number", false;
    double v = s.kind == 's' ? double(std::strtof(c, &end)) : std::strtod(c, &end);
    if (end == c || *end != 0) return why = "`" + text + "` isn't a number", false;
    if (!std::isfinite(v)) return why = "`" + text + "` is past what " + s.type + " holds", false;
    if (s.kind != 'x') return out.real = v, true;
    double scaled = v * double(1ull << s.frac);
    if (scaled != std::floor(scaled)) return why = "`" + text + "` isn't a value " + s.type + " holds: it goes in steps of 1/" + std::to_string(1ull << s.frac), false;
    if (std::fabs(scaled) >= 9223372036854775808.0) return why = "`" + text + "` is outside " + s.type + ", which holds " + s.span, false;
    out.neg = scaled < 0, out.mag = (unsigned long long)std::fabs(scaled);
  }
  if (less(out.neg, out.mag, s.lo_neg, s.lo) || less(s.hi_neg, s.hi, out.neg, out.mag)) {
    return why = "`" + text + "` is outside " + s.type + (s.declared ? ", whose range is " : ", which holds ") + s.span, false;
  }
  return true;
}

}  // namespace mol_tune
)TUNE";

// The C calls the desktop host makes. A host with none of these is a shipping build, and refuses `v`.
const char* const kTuneLink = R"TUNE(
// `v NAME`: NAME is the whole key, module.NAME, the module's last part and NAME, or NAME alone when one module has it.
inline const Spec* find(const std::string& name, std::string& why) {
  const Spec* found = nullptr;
  std::string all;
  for (const Spec& s : specs) {
    std::string key = s.key;
    bool hit = key == name || name == s.name || (key.size() > name.size() && key.compare(key.size() - name.size() - 1, std::string::npos, "." + name) == 0);
    if (!hit) continue;
    if (key == name) return &s;
    all += (all.empty() ? "" : " or ") + key;
    found = found == nullptr ? &s : reinterpret_cast<const Spec*>(1);
  }
  if (found == nullptr) why = "nothing tunable is called " + name + ": tunables.json lists what is";
  else if (found == reinterpret_cast<const Spec*>(1)) why = name + " could be " + all + ": say which", found = nullptr;
  return found;
}

}  // namespace mol_tune

// Checks a value and keeps it, for the next fresh start. No value puts the source's back. `said` is the line to print:
// "Tuned KEY to VALUE: ..." when it's kept, or "Refused v NAME VALUE: why". Returns 1 when it's taken.
extern "C" int keel_tune(const char* name, const char* value, const char** said) {
  using namespace mol_tune;
  static std::string line;
  std::string n = name != nullptr ? name : "", v = value != nullptr ? value : "", why;
  const Spec* s = find(n, why);
  if (s != nullptr && s->fixed != nullptr) why = n + " is fixed: " + s->fixed + ", so changing it takes a rebuild", s = nullptr;
  Value got;
  if (s != nullptr && !v.empty() && !read(*s, v, got, why)) s = nullptr;
  if (s == nullptr) {
    line = "Refused v " + n + (v.empty() ? "" : " " + v) + ": " + why;
    *said = line.c_str();
    return 0;
  }
  Value source;
  std::string ignored;
  bool same = s->written != nullptr && read(*s, s->written, source, ignored) && source == got;
  if (v.empty() || same) kept().erase(s->key);
  else kept()[s->key] = Kept{got, v};
  if (v.empty()) line = std::string("Tuned ") + s->key + " back to the source's " + (s->written != nullptr ? s->written : "value") + ": from tick 0, at the next g";
  else if (same) line = std::string("Tuned ") + s->key + " to " + v + ", as the source has it: from tick 0, at the next g";
  else line = std::string("Tuned ") + s->key + " to " + v + ": from tick 0, at the next g";
  *said = line.c_str();
  return 1;
}

// Puts every kept value in place, and works out again each const that reads one. The host calls this before a fresh start.
extern "C" void keel_tune_apply() { mol_tune::apply(); }

// Forgets every kept value: the source's own are back at the next fresh start.
extern "C" void keel_tune_clear() { mol_tune::kept().clear(); }

// Each kept value, as `KEY VALUE` lines in the table's order: what a tape saves as its `v` lines. Empty when nothing's tuned.
extern "C" const char* keel_tunings() {
  static std::string text;
  text.clear();
  for (const mol_tune::Spec& s : mol_tune::specs) {
    auto it = mol_tune::kept().find(s.key);
    if (it != mol_tune::kept().end()) text += std::string(s.key) + " " + it->second.said + "\n";
  }
  return text.c_str();
}

// sha256 of the sources this build came from, as a molten replay stamps it.
extern "C" const char* keel_tune_source() { return mol_tune::source; }
)TUNE";

std::string spec_line(const TuneItem& t) {
  const Decl& d = *t.decl;
  const Type* type = d.vtype;
  std::string written = written_number(*d.value);
  std::string lo = "false, 0ull, false, 0ull, nullptr, false";
  if (type->kind == TK::Int) {
    Bounds b = bounds_of(type);
    lo = std::string(b.lo < 0 ? "true" : "false") + ", " + magnitude(b.lo) + "ull, " + (b.hi < 0 ? "true" : "false") + ", " + magnitude(b.hi) + "ull, " +
         cpp_text(number_text(b.lo, type->frac) + ".." + number_text(b.hi, type->frac)) + ", " + (type->ranged ? "true" : "false");
  }
  return "  {" + cpp_text(t.key) + ", " + cpp_text(d.name) + ", " + cpp_text(type->name) + ", '" + kind_of(type) + "', " + std::to_string(type->frac) + ", " + lo + ", " +
         (written.empty() ? "nullptr" : cpp_text(written)) + ", " + (t.why.empty() ? "nullptr" : cpp_text(t.why)) + "},\n";
}

}  // namespace

void tune_headers_cpp(const Project& project, const std::vector<TuneItem>& items, const std::vector<std::string>& modules, const std::string& source, std::string& out, std::string& link) {
  (void)project;
  out = kTuneRuntime;
  out.insert(out.rfind("}  // namespace mol_tune"), "inline const char* const source = " + cpp_text(source) + ";\n\n// Every number const of this build: the tunables, and the fixed ones, so `v` can say why.\ninline const Spec specs[] = {\n" + [&] {
    std::string lines;
    for (const TuneItem& t : items) lines += spec_line(t);
    if (items.empty()) lines += "  {\"\", \"\", \"\", 'f', 0, false, 0ull, false, 0ull, nullptr, false, nullptr, \"there are no number consts\"},\n";
    return lines;
  }() + "};\n\n");
  link = "// molten_tune_link.hpp: the C calls the desktop host makes into this play build. Written by the molten tools. Do not edit.\n#pragma once\n#include \"molten_tune.hpp\"\n\nnamespace mol_tune {\n\n// Each module's tunables, after the modules it reads.\ninline void apply() {\n";
  for (const std::string& m : modules) link += "  " + m + "::tune_apply_();\n";
  link += "}\n" + std::string(kTuneLink);
}

std::string tune_table_ts(const Project& project, const std::vector<TuneItem>& items, const std::string& source) {
  (void)project;
  std::string specs;
  for (const TuneItem& t : items) {
    const Decl& d = *t.decl;
    const Type* type = d.vtype;
    std::string written = written_number(*d.value);
    std::string range = "lo: null, hi: null, span: null, declared: false";
    if (type->kind == TK::Int) {
      Bounds b = bounds_of(type);
      range = "lo: " + exact_text(b.lo) + "n, hi: " + exact_text(b.hi) + "n, span: " + json_string(number_text(b.lo, type->frac) + ".." + number_text(b.hi, type->frac)) + ", declared: " + (type->ranged ? "true" : "false");
    }
    bool big = type->kind == TK::Int && (type->bits == 64 || (type->frac > 0 && type->ranged));
    specs += "    { key: " + json_string(t.key) + ", name: " + json_string(d.name) + ", type: " + json_string(type->name) + ", kind: '" + kind_of(type) + "', frac: " + std::to_string(type->frac) +
             ", big: " + (big ? "true" : "false") + ", " + range + ", written: " + (written.empty() ? "null" : json_string(written)) + ", fixed: " + (t.why.empty() ? "null" : json_string(t.why)) + " },\n";
  }
  return "// This play build's tunables. `tune(name, value)` checks a value against the const's type and range and keeps it,\n"
         "// and `retune()` puts every kept value in place and works out again each const that reads one, for a fresh start.\n"
         "const tune$ = {\n  source: " + json_string(source) + ",\n  specs: [\n" + specs + "  ],\n  kept: new Map(),\n" R"TS(  pick(key, otherwise) {
    const k = tune$.kept.get(key)
    return k === undefined ? otherwise : k.value
  },
  // A value for this const as the game holds it, or why it can't be one.
  read(s, text) {
    let raw
    if (s.kind === 'i') {
      if (!/^[+-]?(0[xX][0-9a-fA-F]+|[0-9]+)$/.test(text)) return { why: '`' + text + '` isn\'t a whole number, and ' + s.type + ' holds whole numbers' }
      const neg = text[0] === '-'
      raw = BigInt(text.replace(/^[+-]/, ''))
      if (neg) raw = -raw
    } else {
      const v = s.kind === 's' ? Math.fround(Number(text)) : Number(text)
      if (text === '' || text.trim() !== text || !/^[+-]?[0-9.]/.test(text) || Number.isNaN(v)) return { why: '`' + text + '` isn\'t a number' }
      if (!Number.isFinite(v)) return { why: '`' + text + '` is past what ' + s.type + ' holds' }
      if (s.kind !== 'x') return { value: v }
      const scaled = v * 2 ** s.frac
      if (!Number.isInteger(scaled)) return { why: '`' + text + '` isn\'t a value ' + s.type + ' holds: it goes in steps of 1/' + 2 ** s.frac }
      raw = BigInt(scaled)
    }
    if (raw < s.lo || raw > s.hi) return { why: '`' + text + '` is outside ' + s.type + (s.declared ? ', whose range is ' : ', which holds ') + s.span }
    return { value: s.big ? raw : Number(raw) }
  },
  find(name) {
    const hits = tune$.specs.filter((s) => s.key === name || s.name === name || s.key.endsWith('.' + name))
    const exact = hits.find((s) => s.key === name)
    if (exact) return { spec: exact }
    if (hits.length === 1) return { spec: hits[0] }
    if (hits.length === 0) return { why: 'nothing tunable is called ' + name + ': tunables.json lists what is' }
    return { why: name + ' could be ' + hits.map((s) => s.key).join(' or ') + ': say which' }
  },
}

// Every tunable: its key, name, type and the source's value.
export const tunables = tune$.specs.filter((s) => !s.fixed).map((s) => ({ key: s.key, name: s.name, type: s.type, written: s.written }))

// Checks a value and keeps it, for the next fresh start. No value puts the source's back. The same lines the desktop host prints.
export function tune(name, value) {
  const found = tune$.find(name)
  let why = found.why
  const s = found.spec
  if (s && s.fixed) why = name + ' is fixed: ' + s.fixed + ', so changing it takes a rebuild'
  const got = s && !s.fixed && value ? tune$.read(s, value) : {}
  if (got.why) why = got.why
  if (why) return { ok: false, said: 'Refused v ' + name + (value ? ' ' + value : '') + ': ' + why }
  const source = s.written !== null && value ? tune$.read(s, s.written) : {}
  const same = value && source.value !== undefined && source.value === got.value
  if (!value || same) tune$.kept.delete(s.key)
  else tune$.kept.set(s.key, { value: got.value, said: value })
  if (!value) return { ok: true, said: 'Tuned ' + s.key + ' back to the source\'s ' + (s.written ?? 'value') + ': from tick 0, at the next g' }
  return { ok: true, said: 'Tuned ' + s.key + ' to ' + value + (same ? ', as the source has it' : '') + ': from tick 0, at the next g' }
}

// Each kept value, as `KEY VALUE` lines in the table's order: what a tape saves as its `v` lines.
export function tunings() {
  return tune$.specs.filter((s) => tune$.kept.has(s.key)).map((s) => s.key + ' ' + tune$.kept.get(s.key).said + '\n').join('')
}

)TS";
}

}  // namespace molten
