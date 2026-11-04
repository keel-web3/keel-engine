#include "tunables.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <tuple>

#include "check.hpp"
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
std::string file_of(const Project& project, int file, const std::string& entry) {
  std::string path = project.files[size_t(file)].path;
  std::error_code ec;
  fs::path from = fs::absolute(fs::path(entry), ec).parent_path();
  fs::path rel = fs::absolute(path, ec).lexically_relative(from);
  return rel.empty() ? path : rel.generic_string();
}

std::string key_of(const Module& m, const Decl& d) { return m.name + "." + d.name; }

using DiagKey = std::tuple<int, int, int, int>;

DiagKey diag_key(const Diagnostic& d) { return {int(d.code), d.span.file, d.span.line, d.span.col}; }

// One check of the project with some consts read as ranges.
struct Probed {
  bool ok = false;         // Nothing broke that didn't before.
  bool explained = true;   // Each new diagnostic is a break, and each break says how far the const under search goes.
  bool value_only = false;  // A break needs the const's one value: it can't move.
  std::vector<RangeBreak> breaks;
  RangeBreak first;        // What broke first, for `v` to say.
  std::unique_ptr<Project> project;
};

// The search for each folded const's range. Every probe loads and checks the project again, since checking changes it.
class RangeSearch {
 public:
  RangeSearch(const std::vector<std::string>& paths, const Diagnostics& checked) : paths_(paths) {
    for (const Diagnostic& d : checked.all()) before_.insert(diag_key(d));
  }

  Probed probe(const std::map<std::string, Bounds>& ranges, const std::string& searching, Exact value) {
    Probed out;
    out.project = std::make_unique<Project>();
    Diagnostics diags;
    if (!load_project(paths_, *out.project, diags)) {
      out.explained = false;
      return out;
    }
    RangeProbe read;
    for (const auto& m : out.project->modules) {
      for (const DeclP& d : m->decls) {
        if (d->kind != DK::Const) continue;
        std::string key = key_of(*m, *d);
        auto it = ranges.find(key);
        if (it != ranges.end()) read.ranges[d.get()] = it->second;
        if (key == searching) read.searching = d.get();
      }
    }
    read.value = value;
    out.project->probe = &read;
    check_project(*out.project, diags);
    out.project->probe = nullptr;
    out.breaks = read.breaks;
    std::set<std::tuple<int, int, int>> broke;
    for (const RangeBreak& b : out.breaks) {
      broke.insert({b.at.file, b.at.line, b.at.col});
      out.value_only = out.value_only || !b.narrows;
    }
    bool fresh = false;
    for (const Diagnostic& d : diags.all()) {
      if (before_.count(diag_key(d)) != 0) continue;
      if (!fresh) out.first = {d.span, d.message, false, {}};
      fresh = true;
      if (broke.count({d.span.file, d.span.line, d.span.col}) == 0) out.explained = false;
    }
    if (!out.breaks.empty()) out.first = out.breaks[0];
    out.ok = !fresh && out.breaks.empty();
    out.explained = out.explained && !out.value_only;
    probes += 1;
    return out;
  }

  // The project the last probe that held was checked into, and its ranges: each range found ends on one.
  void keep(const std::map<std::string, Bounds>& ranges, Probed& p) {
    held_ranges = ranges;
    held = std::move(p.project);
  }

  int probes = 0;
  std::map<std::string, Bounds> held_ranges;
  std::unique_ptr<Project> held;

 private:
  std::vector<std::string> paths_;
  std::set<DiagKey> before_;
};

std::string where(const Project& project, const RangeBreak& b, const std::string& entry) { return file_of(project, b.at.file, entry) + ":" + std::to_string(b.at.line); }

// A note on what breaks past an end: where, and what it checks.
std::string break_note(const Project& project, const RangeBreak& b, const std::string& entry) { return where(project, b, entry) + ": " + b.why; }

struct Found {
  Bounds range;           // Its own value alone when it can't move.
  RangeBreak below, above;
  bool has_below = false, has_above = false;
  std::string fixed;      // Why it can't move, when it can't.
};

// The widest range of values around `v`, inside `type`, that every check holds for with the ranges already found.
// Each probe that fails says, check by check, how far the const could go; that range is tried next. Where a failure
// says nothing, ends are found by halving.
Found find_range(RangeSearch& search, const std::map<std::string, Bounds>& found, const std::string& key, Exact v, Bounds type) {
  Found out;
  out.range = type;
  std::map<std::string, Bounds> ranges = found;
  const auto attempt = [&](Bounds r) {
    ranges[key] = r;
    Probed p = search.probe(ranges, key, v);
    if (p.ok) search.keep(ranges, p);
    return p;
  };
  for (int round = 0;; round += 1) {
    Probed p = attempt(out.range);
    if (p.ok) return out;
    for (const RangeBreak& b : p.breaks) {
      if (b.narrows) continue;
      out.range = {v, v};
      out.fixed = b.why;
      out.below = b;
      return out;
    }
    if (!p.explained || round == 5) break;
    Bounds next = out.range;
    for (const RangeBreak& b : p.breaks) {
      if (b.fits.lo > next.lo) next.lo = b.fits.lo, out.below = b, out.has_below = true;
      if (b.fits.hi < next.hi) next.hi = b.fits.hi, out.above = b, out.has_above = true;
    }
    if (next.lo == out.range.lo && next.hi == out.range.hi) break;
    out.range = next;
    if (next.lo == next.hi) return out;
  }
  // Halving: the lowest low that holds up to the value, then the highest high from there. A narrower range holds
  // whatever a wider one does, so each end is one place.
  Bounds within = out.range;
  Exact pass = v, fail = within.lo - 1;
  if (v > within.lo) {
    Probed p = attempt({v - 1, v});
    if (!p.ok) fail = v - 1, out.below = p.first, out.has_below = true;
    else pass = v - 1;
  }
  while (pass - fail > 1) {
    Exact mid = fail + (pass - fail) / 2;
    Probed p = attempt({mid, v});
    if (p.ok) pass = mid;
    else fail = mid, out.below = p.first, out.has_below = true;
  }
  Exact lo = pass;
  pass = v, fail = within.hi + 1;
  if (v < within.hi) {
    Probed p = attempt({lo, v + 1});
    if (!p.ok) fail = v + 1, out.above = p.first, out.has_above = true;
    else pass = v + 1;
  }
  while (fail - pass > 1) {
    Exact mid = pass + (fail - pass) / 2;
    Probed p = attempt({lo, mid});
    if (p.ok) pass = mid;
    else fail = mid, out.above = p.first, out.has_above = true;
  }
  out.range = {lo, pass};
  out.has_below = out.has_below && lo > type.lo;
  out.has_above = out.has_above && pass < type.hi;
  return out;
}

}  // namespace

TunePlan plan_tunables(Project& project, const std::vector<std::string>& paths, const Diagnostics* checked) {
  // Each whole-number const a proof was worked out from, and where it is.
  std::map<const Decl*, const Module*> home;
  std::set<std::string> folded;
  for (const auto& m : project.modules) {
    std::set<std::string> anims = anim_counts(*m);
    for (const DeclP& d : m->decls) {
      home[d.get()] = m.get();
      if (is_number_const(*d) && anims.count(d->name) == 0 && project.folded_consts.count(d.get()) != 0) folded.insert(key_of(*m, *d));
    }
  }
  std::map<std::string, Found> found;
  std::map<std::string, std::string> moves_with;  // A folded const worked out from a tunable: it moves with that one.
  if (!paths.empty() && checked != nullptr && !folded.empty()) {
    RangeSearch search(paths, *checked);
    std::map<std::string, Bounds> ranges;
    // The consts a const reads come first, so one worked out from a tunable is left to move with it.
    std::set<const Decl*> seen;
    std::function<void(const Decl*)> visit = [&](const Decl* d) {
      if (!seen.insert(d).second) return;
      for (const Decl* read : d->reads) visit(read);
      const Module* m = home[d];
      if (m == nullptr || folded.count(key_of(*m, *d)) == 0) return;
      std::string key = key_of(*m, *d);
      std::function<std::string(const Decl*, int)> moving = [&](const Decl* x, int depth) -> std::string {
        if (depth > 16) return "";
        for (const Decl* read : x->reads) {
          const Module* rm = home[read];
          if (rm != nullptr && (ranges.count(key_of(*rm, *read)) != 0 || (is_number_const(*read) && folded.count(key_of(*rm, *read)) == 0 && anim_counts(*rm).count(read->name) == 0))) return read->name;
          std::string deeper = moving(read, depth + 1);
          if (!deeper.empty()) return deeper;
        }
        return "";
      };
      std::string from = moving(d, 0);
      if (!from.empty()) return void(moves_with[key] = from);
      auto value = project.folded_values.find(d);
      Bounds type = bounds_of(d->vtype);
      if (value == project.folded_values.end() || type.lo == type.hi) return;
      Found f = find_range(search, ranges, key, value->second, type);
      if (f.range.lo != f.range.hi) ranges[key] = f.range;
      found[key] = f;
    };
    for (const auto& m : project.modules) {
      for (const DeclP& d : m->decls) visit(d.get());
    }
    // What's lowered is what was checked with every range at once: the probe the last range found held on.
    if (!ranges.empty()) {
      bool same = search.held != nullptr && search.held_ranges.size() == ranges.size();
      for (const auto& [key, r] : ranges) {
        auto it = search.held_ranges.find(key);
        same = same && it != search.held_ranges.end() && it->second.lo == r.lo && it->second.hi == r.hi;
      }
      if (!same) {
        Probed all = search.probe(ranges, "", 0);
        if (all.ok) search.keep(ranges, all);
        else search.held = nullptr;
      }
      if (search.held != nullptr) project = std::move(*search.held);
      else found.clear(), moves_with.clear();
    }
    // How many checks the search took, for timing a play build.
    if (std::getenv("MOLTEN_TUNE_PROBES") != nullptr) std::fprintf(stderr, "molten: %d range probes for %zu folded consts\n", search.probes, folded.size());
  }

  TunePlan plan;
  std::vector<const Decl*> consts;
  const std::string entry = paths.empty() ? "" : paths[0];
  for (const auto& m : project.modules) {
    std::set<std::string> anims = anim_counts(*m);
    for (const DeclP& d : m->decls) {
      if (d->kind == DK::Const && !d->stub) consts.push_back(d.get());
      if (!is_number_const(*d)) continue;
      std::string key = key_of(*m, *d);
      auto f = found.find(key);
      if (anims.count(d->name) != 0) plan.fixed[d.get()] = "it's an animation's count, which cuts the art";
      else if (moves_with.count(key) != 0) plan.fixed[d.get()] = "it's worked out from " + moves_with[key] + ", which is tunable, so it moves with that";
      else if (f != found.end() && f->second.range.lo != f->second.range.hi) {
        plan.tunable.insert(d.get());
        Proven& p = plan.proven[d.get()];
        p.range = f->second.range;
        if (f->second.has_below) p.below = break_note(project, f->second.below, entry);
        if (f->second.has_above) p.above = break_note(project, f->second.above, entry);
      } else if (f != found.end() && !f->second.fixed.empty()) {
        plan.fixed[d.get()] = f->second.fixed + " (" + where(project, f->second.below, entry) + ")";
      } else if (f != found.end() && (f->second.has_above || f->second.has_below)) {
        const RangeBreak& b = f->second.has_above ? f->second.above : f->second.below;
        plan.fixed[d.get()] = "every proof from it holds for its own value only: " + break_note(project, b, entry);
      } else if (folded.count(key) != 0 || project.folded_consts.count(d.get()) != 0) {
        plan.fixed[d.get()] = "the compiler worked a range, a proof or a check out from its value";
      } else plan.tunable.insert(d.get());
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
      auto proven = plan.proven.find(d.get());
      out.push_back({d.get(), m, m->name + "." + d->name, fixed == plan.fixed.end() ? "" : fixed->second, proven == plan.proven.end() ? nullptr : &proven->second});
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
    std::string range = "null", proofs;
    if (type->kind == TK::Int) {
      Bounds b = bounds_of(type), held = t.proven != nullptr ? t.proven->range : b;
      bool declared = type->ranged && held.lo == b.lo && held.hi == b.hi;
      range = "{\"low\": " + number_text(held.lo, type->frac) + ", \"high\": " + number_text(held.hi, type->frac) + ", \"from\": \"" + (declared ? "declared" : "proven") + "\"}";
      // What breaks past each end the compiler proved, where that isn't the type's own.
      if (t.proven != nullptr && (!t.proven->below.empty() || !t.proven->above.empty())) {
        proofs = ", \"breaks\": {\"below\": " + (t.proven->below.empty() ? "null" : json_string(t.proven->below)) + ", \"above\": " + (t.proven->above.empty() ? "null" : json_string(t.proven->above)) + "}";
      }
    }
    out += std::string(first ? "\n" : ",\n") + "    {\"name\": " + json_string(d.name) + ", \"module\": " + json_string(t.module->name) + ", \"key\": " + json_string(t.key) +
           ", \"type\": " + json_string(type->name) + ", \"file\": " + json_string(file_of(project, d.span.file, entry)) + ", \"line\": " + std::to_string(d.span.line) +
           ", \"value\": " + value + ", \"written\": " + json_string(format_expr(*d.value)) + ", \"range\": " + range + proofs + "}";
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
  const char* span;     // The type's lo..hi as numbers, or null for a real
  bool declared;        // The range is the type's own `in lo..hi`.
  const char* proven;   // lo..hi, where the compiler proved its checks for those values only, or null for the type's own.
  const char* below;    // What breaks below lo and above hi, as `file:line: what it checks`, or null at the type's end.
  const char* above;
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
  bool low = less(out.neg, out.mag, s.lo_neg, s.lo), high = less(s.hi_neg, s.hi, out.neg, out.mag);
  const char* broken = low ? s.below : high ? s.above : nullptr;
  if (broken != nullptr) return why = "`" + text + "` is outside " + s.proven + ", the values the compiler proved " + s.name + "'s checks for: past " + (low ? "the low end, " : "the high end, ") + broken, false;
  if (low || high) return why = "`" + text + "` is outside " + s.type + (s.declared ? ", whose range is " : ", which holds ") + s.span, false;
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
  std::string lo = "false, 0ull, false, 0ull, nullptr, false, nullptr, nullptr, nullptr";
  if (type->kind == TK::Int) {
    Bounds b = bounds_of(type), held = t.proven != nullptr ? t.proven->range : b;
    const auto text_or_null = [](const std::string& s) { return s.empty() ? std::string("nullptr") : cpp_text(s); };
    bool narrower = held.lo != b.lo || held.hi != b.hi;
    lo = std::string(held.lo < 0 ? "true" : "false") + ", " + magnitude(held.lo) + "ull, " + (held.hi < 0 ? "true" : "false") + ", " + magnitude(held.hi) + "ull, " +
         cpp_text(number_text(b.lo, type->frac) + ".." + number_text(b.hi, type->frac)) + ", " + (type->ranged ? "true" : "false") + ", " +
         (narrower ? cpp_text(number_text(held.lo, type->frac) + ".." + number_text(held.hi, type->frac)) : "nullptr") + ", " + text_or_null(narrower ? t.proven->below : "") + ", " +
         text_or_null(narrower ? t.proven->above : "");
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
    if (items.empty()) lines += "  {\"\", \"\", \"\", 'f', 0, false, 0ull, false, 0ull, nullptr, false, nullptr, nullptr, nullptr, nullptr, \"there are no number consts\"},\n";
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
    std::string range = "lo: null, hi: null, span: null, declared: false, proven: null, below: null, above: null";
    if (type->kind == TK::Int) {
      Bounds b = bounds_of(type), held = t.proven != nullptr ? t.proven->range : b;
      bool narrower = held.lo != b.lo || held.hi != b.hi;
      const auto text_or_null = [](const std::string& s) { return s.empty() ? std::string("null") : json_string(s); };
      range = "lo: " + exact_text(held.lo) + "n, hi: " + exact_text(held.hi) + "n, span: " + json_string(number_text(b.lo, type->frac) + ".." + number_text(b.hi, type->frac)) + ", declared: " + (type->ranged ? "true" : "false") +
              ", proven: " + (narrower ? json_string(number_text(held.lo, type->frac) + ".." + number_text(held.hi, type->frac)) : "null") + ", below: " + text_or_null(narrower ? t.proven->below : "") +
              ", above: " + text_or_null(narrower ? t.proven->above : "");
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
    const broken = raw < s.lo ? s.below : raw > s.hi ? s.above : null
    if (broken) return { why: '`' + text + '` is outside ' + s.proven + ', the values the compiler proved ' + s.name + '\'s checks for: past ' + (raw < s.lo ? 'the low end, ' : 'the high end, ') + broken }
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
