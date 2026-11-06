// Data tables (M21): `molten table` and the object editor's edit ops. See tables.hpp.
#include "tables.hpp"
#include "weights.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>

#include "check.hpp"
#include "format.hpp"
#include "from.hpp"
#include "json.hpp"
#include "parser.hpp"
#include "project_file.hpp"
#include "tools.hpp"
#include "tunables.hpp"
#include "types.hpp"

namespace molten {

namespace {

std::string q(const std::string& s) { return json_string(s); }

bool is_field(const Decl& d) { return d.kind == DK::Key || d.kind == DK::In || d.kind == DK::Var || d.kind == DK::Let || d.kind == DK::Art; }

const char* member_word(DK k) {
  switch (k) {
    case DK::Key: return "key";
    case DK::In: return "in";
    case DK::Var: return "var";
    case DK::Let: return "let";
    case DK::Art: return "art";
    default: return "";
  }
}

const char* how_word(const std::string& how) {
  if (how == "=") return "set";
  if (how == "+=") return "add";
  if (how == "*=") return "mul";
  if (how == "in") return "clamp";
  return "whole";
}

std::string how_op(const std::string& word) {
  if (word == "set") return "=";
  if (word == "add") return "+=";
  if (word == "mul") return "*=";
  if (word == "clamp") return "in";
  return "";
}

// The shortest spelling that reads back as the same double.
std::string number(double v) {
  char text[40];
  if (v == std::floor(v) && std::fabs(v) < 1e17) {
    std::snprintf(text, sizeof text, "%.0f", v);
    return text;
  }
  for (int digits = 1; digits <= 17; digits += 1) {
    std::snprintf(text, sizeof text, "%.*g", digits, v);
    if (std::strtod(text, nullptr) == v) break;
  }
  return text;
}

double literal(const std::string& text) {
  if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) return double(std::strtoull(text.c_str(), nullptr, 16));
  return std::strtod(text.c_str(), nullptr);
}

// What a value works out to, from literals, consts and min, max and clamp: a number, a bool or an enum member. False
// when it reads anything else (a row's own field, a call).
struct Worked {
  enum { Number, Bool, Enum } kind = Number;
  double n = 0;
  std::string text;
};
bool work_out(const Expr& e, Worked& out, int depth = 0) {
  if (depth > 32) return false;
  switch (e.kind) {
    case EK::Int:
    case EK::Float:
      out = {Worked::Number, literal(e.text), ""};
      return true;
    case EK::Bool:
      out = {Worked::Bool, e.text == "true" ? 1.0 : 0.0, e.text};
      return true;
    case EK::None:
    case EK::Name:
      if (e.ref == Ref::Enum) return out = {Worked::Enum, 0, e.text}, true;
      if (e.kind == EK::Name && e.ref == Ref::Const && e.decl != nullptr && e.decl->value) return work_out(*e.decl->value, out, depth + 1);
      return false;
    case EK::Paren:
      return work_out(*e.kids[0], out, depth + 1);
    case EK::Unary: {
      if (e.text != "-" || !work_out(*e.kids[0], out, depth + 1) || out.kind != Worked::Number) return false;
      out.n = -out.n;
      return true;
    }
    case EK::Binary: {
      Worked a, b;
      if (!work_out(*e.kids[0], a, depth + 1) || !work_out(*e.kids[1], b, depth + 1) || a.kind != Worked::Number || b.kind != Worked::Number) return false;
      if (e.text == "+") out.n = a.n + b.n;
      else if (e.text == "-") out.n = a.n - b.n;
      else if (e.text == "*") out.n = a.n * b.n;
      else if (e.text == "/" && b.n != 0) out.n = a.n / b.n;
      else return false;
      out.kind = Worked::Number;
      return std::isfinite(out.n);
    }
    case EK::Call: {
      if (e.kids.empty() || e.kids[0]->kind != EK::Name || (e.kids[0]->ref != Ref::Builtin && e.kids[0]->ref != Ref::Unknown)) return false;
      const std::string& f = e.kids[0]->text;
      std::vector<double> args;
      for (size_t i = 1; i < e.kids.size(); i += 1) {
        Worked w;
        if (!work_out(*e.kids[i], w, depth + 1) || w.kind != Worked::Number) return false;
        args.push_back(w.n);
      }
      out.kind = Worked::Number;
      if (f == "min" && args.size() == 2) return out.n = std::min(args[0], args[1]), true;
      if (f == "max" && args.size() == 2) return out.n = std::max(args[0], args[1]), true;
      if (f == "clamp" && args.size() == 3) return out.n = std::min(std::max(args[0], args[1]), args[2]), true;
      return false;
    }
    default:
      return false;
  }
}

std::string span_json(const Project& p, const Span& s) {
  const std::string file = size_t(s.file) < p.files.size() ? p.files[size_t(s.file)].path : "";
  return "{\"file\":" + q(file) + ",\"line\":" + std::to_string(s.line) + ",\"col\":" + std::to_string(s.col) + ",\"endLine\":" + std::to_string(s.end_line) +
         ",\"endCol\":" + std::to_string(s.end_col) + "}";
}

std::string range_json(const Type* t, const Bounds* proven) {
  if (t == nullptr || t->kind != TK::Int) return "null";
  Bounds b = bounds_of(t), held = proven != nullptr ? *proven : b;
  const bool narrowed = proven != nullptr && (held.lo != b.lo || held.hi != b.hi);
  return "{\"low\":" + number_text(held.lo, t->frac) + ",\"high\":" + number_text(held.hi, t->frac) + ",\"from\":\"" + (narrowed ? "proven" : t->ranged ? "declared" : "type") + "\"}";
}

void walk_expr(const Expr& e, const std::function<void(const Expr&)>& f) {
  f(e);
  for (const ExprP& k : e.kids) walk_expr(*k, f);
  for (const ExprP& k : e.parts) walk_expr(*k, f);
}

struct Table {
  Project& project;
  const TunePlan& plan;
  std::map<const Decl*, const Module*> home;
  std::map<std::string, const Decl*> kinds;  // Every kind and state by name, for refers.
  std::map<const Decl*, std::vector<const Decl*>> derived;

  std::string field_json(const Decl& k, const Decl& m) {
    std::string out = "{\"name\":" + q(m.name) + ",\"member\":\"" + member_word(m.kind) + "\",\"type\":" + q(m.type ? format_type(*m.type) : m.vtype != nullptr ? m.vtype->name : "");
    // The const it reads, for its range: the type's, narrowed to what was proven where a play build tunes it.
    const Bounds* proven = nullptr;
    std::string reads;
    std::set<const Decl*> seen;
    if (m.value) {
      walk_expr(*m.value, [&](const Expr& e) {
        if (e.kind != EK::Name || e.ref != Ref::Const || e.decl == nullptr || !seen.insert(e.decl).second) return;
        const Decl& c = *e.decl;
        const Module* cm = home.count(&c) ? home[&c] : nullptr;
        auto pr = plan.proven.find(&c);
        auto fixed = plan.fixed.find(&c);
        const bool tunable = plan.tunable.count(&c) != 0;
        reads += std::string(reads.empty() ? "" : ",") + "{\"name\":" + q(c.name) + ",\"key\":" + q((cm ? cm->name + "." : std::string()) + c.name) + ",\"tunable\":" + (tunable ? "true" : "false") +
                 ",\"range\":" + range_json(c.vtype, pr == plan.proven.end() ? nullptr : &pr->second.range) + (fixed == plan.fixed.end() ? "" : ",\"fixed\":" + q(fixed->second)) + "}";
        if (pr != plan.proven.end() && c.vtype == m.vtype && m.value->kind == EK::Name) proven = &pr->second.range;
      });
    }
    out += ",\"range\":" + range_json(m.vtype, proven);
    out += ",\"text\":" + (m.value ? q(format_expr(*m.value)) : std::string("null"));
    Worked w;
    std::string value = "null", refers = "null";
    if (m.value && work_out(*m.value, w)) {
      if (w.kind == Worked::Enum) {
        value = q(w.text);
        if (kinds.count(w.text) != 0) refers = q(w.text);
      } else if (w.kind == Worked::Bool) {
        value = w.text;
      } else if (m.vtype != nullptr && m.vtype->kind == TK::Int) {
        // A whole number's value, held as its type holds it; a sum that leaves the type says nothing.
        Bounds b = bounds_of(m.vtype);
        const double scale = std::ldexp(1.0, m.vtype->frac);
        const double raw = std::nearbyint(w.n * scale);
        if (raw >= double(b.lo) && raw <= double(b.hi)) value = number(raw / scale);
      } else {
        value = number(w.n);
      }
    }
    out += ",\"value\":" + value;
    // Where it comes from.
    Span at = m.span;
    if (!k.expanded || m.inherited == nullptr) {
      out += ",\"origin\":\"base\",\"in\":" + q(k.name);
    } else if (!m.overrides.empty() || m.origin_kind == &k) {
      std::string ops;
      if (m.overrides.empty()) {
        ops = "{\"how\":\"whole\",\"text\":" + q(format_header(m)) + ",\"span\":" + span_json(project, m.span) + "}";
      }
      for (const Decl* o : m.overrides) {
        ops += std::string(ops.empty() ? "" : ",") + "{\"how\":\"" + how_word(o->how) + "\",\"text\":" + q(format_header(*o)) + ",\"span\":" + span_json(project, o->span) + "}";
        at = o->span;
      }
      out += ",\"origin\":\"override\",\"in\":" + q(k.name) + ",\"ops\":[" + ops + "],\"base\":" + (m.inherited->value ? q(format_expr(*m.inherited->value)) : std::string("null"));
    } else {
      out += ",\"origin\":\"base\",\"in\":" + q(m.origin_kind != nullptr ? m.origin_kind->name : k.base);
    }
    out += ",\"reads\":[" + reads + "],\"refers\":" + refers + ",\"span\":" + span_json(project, at) + "}";
    return out;
  }

  // The things the level places of this kind: what the level sets of each row.
  std::string rows_json(const Decl& k, const Level* level) {
    if (level == nullptr) return "[]";
    auto field_named = [&](const std::string& n) -> const Decl* {
      for (const DeclP& m : k.members) {
        if ((m->kind == DK::In || m->kind == DK::Key) && m->name == n) return m.get();
      }
      return nullptr;
    };
    const Decl* key = nullptr;
    for (const DeclP& m : k.members) {
      if (m->kind == DK::Key) key = m.get();
    }
    std::string out;
    for (const LevelThing& t : level->things) {
      if (t.kind != k.name) continue;
      std::string values;
      auto put = [&](const Decl* f, const LJ& v, const std::string& set) {
        if (f == nullptr || v.kind == LJ::Null) return;
        values += std::string(values.empty() ? "" : ",") + q(f->name) + ":{\"value\":" + write_lj(v) + ",\"origin\":\"level\",\"set\":" + q(set) + "}";
      };
      put(key, t.key, "key");
      put(field_named("owner"), t.owner, "owner");
      if (t.at.kind == LJ::Arr && t.at.items.size() == 2) {
        const bool start = field_named("start_x") != nullptr;
        put(field_named(start ? "start_x" : "x"), t.at.items[0], "at[0]");
        put(field_named(start ? "start_y" : "y"), t.at.items[1], "at[1]");
      }
      for (const auto& [name, v] : t.fields) put(field_named(name), v, "fields." + name);
      out += std::string(out.empty() ? "" : ",") + "{\"key\":" + write_lj(t.key) + ",\"owner\":" + write_lj(t.owner) + ",\"at\":" + write_lj(t.at) + ",\"line\":" + std::to_string(t.line) +
             ",\"values\":{" + values + "}}";
    }
    return "[" + out + "]";
  }

  std::string tree_json(const Decl& k) {
    std::string kids;
    for (const Decl* d : derived[&k]) kids += std::string(kids.empty() ? "" : ",") + tree_json(*d);
    return "{\"kind\":" + q(k.name) + ",\"module\":" + q(home[&k]->name) + ",\"derived\":[" + kids + "]}";
  }
};

bool table_like(const Decl& d) {
  if (d.hidden || (d.kind != DK::Kind && d.kind != DK::State)) return false;
  for (const DeclP& m : d.members) {
    if (is_field(*m)) return true;
  }
  return false;
}

}  // namespace

bool table_default(const Expr& e, LJ& out, int depth) {
  if (depth > 32) return false;
  if (e.kind == EK::Paren) return table_default(*e.kids[0], out, depth + 1);
  if (e.kind == EK::Name && e.ref == Ref::Const && e.decl && e.decl->value) return table_default(*e.decl->value, out, depth + 1);
  if (e.kind == EK::None && e.ref != Ref::Enum) { out = LJ{}; return true; }
  if (e.kind == EK::Str && e.parts.empty()) { std::string why; return parse_lj(e.text, out, why); }
  if (e.kind == EK::Call && e.ref == Ref::Build && e.type) {
    out = LJ{};
    out.kind = e.type->kind == TK::Vec3 ? LJ::Arr : LJ::Obj;
    for (size_t i = 1; i < e.kids.size(); ++i) {
      LJ value;
      if (!table_default(*e.kids[i], value, depth + 1)) return false;
      if (out.kind == LJ::Arr) out.items.push_back(std::move(value));
      else {
        const std::string name = i - 1 < e.arg_names.size() && !e.arg_names[i - 1].empty() ? e.arg_names[i - 1] : e.type->decl->members[i - 1]->name;
        out.fields.emplace_back(name, std::move(value));
      }
    }
    return true;
  }
  Worked w;
  if (!work_out(e, w, depth)) return false;
  out = LJ{};
  if (w.kind == Worked::Enum) { out.kind = LJ::Str; out.text = w.text; }
  else if (w.kind == Worked::Bool) { out.kind = LJ::Bool; out.yes = w.n != 0; }
  else { if (!std::isfinite(w.n)) return false; out.kind = LJ::Num; out.text = number(w.n); }
  return true;
}

int run_table(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  std::string entry = a.plain.empty() ? "" : a.plain[0];
  if (entry.empty()) {
    ProjectFile p = find_project_file(".");
    if (p.found && p.error.empty()) entry = p.entry;
  }
  if (entry.empty() || a.plain.size() > 2) return usage("table takes an ENTRY (or a molten.json with one) and an optional KIND", a.json);
  const std::string only = a.plain.size() > 1 ? a.plain[1] : "";
  Project project;
  Diagnostics diags;
  bool loaded = load_project({entry}, project, diags);
  if (loaded) check_project(project, diags);
  Items problems = all_errors(project, diags);
  if (!loaded || !problems.empty()) return report(problems, a.json, "error", false);
  // What a play build would tune, with each const's proven range: the object editor's ranges.
  TunePlan plan = plan_tunables(project, {entry}, &diags);
  Table t{project, plan, {}, {}, {}};
  std::vector<const Decl*> order;
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      t.home[d.get()] = m.get();
      if (!table_like(*d)) continue;
      t.kinds[d->name] = d.get();
      order.push_back(d.get());
    }
  }
  for (const Decl* d : order) {
    if (d->base_decl != nullptr) t.derived[d->base_decl].push_back(d);
  }
  if (!only.empty() && t.kinds.count(only) == 0) return tool_error(Code::MOL0605, entry, "no kind or state with fields is named `" + only + "`", a.json);
  Level level;
  bool have_level = false;
  if (!played_level(project).empty()) {
    std::vector<LevelProblem> level_problems;
    have_level = read_level(played_level(project), level, level_problems);
  }
  std::string kinds_out, tree;
  for (const Decl* d : order) {
    if (!only.empty() && d->name != only) continue;
    std::string fields, chain, kids;
    for (const DeclP& m : d->members) {
      if (is_field(*m) && !m->hidden) fields += std::string(fields.empty() ? "\n" : ",\n") + "    " + t.field_json(*d, *m);
    }
    for (const Decl* b : from_chain(*d)) chain += std::string(chain.empty() ? "" : ",") + q(b->name);
    for (const Decl* c : t.derived[d]) kids += std::string(kids.empty() ? "" : ",") + q(c->name);
    const Module* m = t.home[d];
    kinds_out += std::string(kinds_out.empty() ? "\n" : ",\n") + "  {\"name\":" + q(d->name) + ",\"sort\":\"" + (d->kind == DK::Kind ? "kind" : "state") + "\",\"module\":" + q(m->name) +
                 ",\"file\":" + q(project.files[size_t(m->file)].path) + ",\"span\":" + span_json(project, d->span) + ",\"from\":" + (d->base.empty() ? "null" : q(d->base)) + ",\"chain\":[" + chain +
                 "],\"derived\":[" + kids + "],\"fields\":[" + fields + "],\n   \"rows\":" + t.rows_json(*d, have_level ? &level : nullptr) + "}";
  }
  for (const Decl* d : order) {
    if (d->base_decl == nullptr || t.kinds.count(d->base_decl->name) == 0) tree += std::string(tree.empty() ? "" : ",") + t.tree_json(*d);
  }
  if (a.json) {
    std::fputs(("{\"schema\":\"molten-table@1\",\"entry\":" + q(entry) + ",\"kinds\":[" + kinds_out + "],\n\"tree\":[" + tree + "]}\n").c_str(), stdout);
    return 0;
  }
  for (const Decl* d : order) {
    if (!only.empty() && d->name != only) continue;
    std::printf("%s %s%s\n", d->kind == DK::Kind ? "kind" : "state", d->name.c_str(), d->base.empty() ? "" : (" from " + d->base).c_str());
    for (const DeclP& m : d->members) {
      if (!is_field(*m) || m->hidden) continue;
      const char* origin = !d->expanded || m->inherited == nullptr ? "" : (!m->overrides.empty() || m->origin_kind == d) ? "  (changed here)" : "";
      std::printf("  %s %s%s%s%s\n", member_word(m->kind), m->name.c_str(), m->type ? (": " + format_type(*m->type)).c_str() : "", m->value ? (" = " + format_expr(*m->value)).c_str() : "", origin);
    }
  }
  return 0;
}

// --- The object editor's ops on the source. ---

namespace {

const LJ* at(const LJ& op, const char* name) { return op.find(name); }
std::string text_of(const LJ& op, const char* name) {
  const LJ* v = op.find(name);
  return v != nullptr && (v->kind == LJ::Str || v->kind == LJ::Num) ? v->text : "";
}
LJ str(const std::string& s) {
  LJ v;
  v.kind = LJ::Str;
  v.text = s;
  return v;
}
LJ num(long long n) {
  LJ v;
  v.kind = LJ::Num;
  v.text = std::to_string(n);
  return v;
}
LJ boolean(bool b) {
  LJ v;
  v.kind = LJ::Bool;
  v.yes = b;
  return v;
}
LJ obj(std::vector<std::pair<std::string, LJ>> fields) {
  LJ v;
  v.kind = LJ::Obj;
  v.fields = std::move(fields);
  return v;
}
LJ arr(std::vector<LJ> items) {
  LJ v;
  v.kind = LJ::Arr;
  v.items = std::move(items);
  return v;
}

// A value as the op gives it: Molten text, or a JSON number or bool.
bool value_text(const LJ* v, std::string& out) {
  if (v == nullptr) return false;
  if (v->kind == LJ::Str || v->kind == LJ::Num) return out = v->text, !out.empty();
  if (v->kind == LJ::Bool) return out = v->yes ? "true" : "false", true;
  return false;
}

bool is_name(const std::string& s) {
  if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
  for (char c : s) {
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
  }
  return true;
}

// Members parsed from text, as they'd sit in a kind with a base.
std::vector<DeclP> members_from(const std::string& text, std::string& why) {
  Diagnostics diags;
  auto m = parse_module("module edit\n\nkind K from B {\n" + text + "\n}\n", 0, diags);
  std::vector<DeclP> out;
  if (!m || m->decls.size() < 2) {
    for (const Diagnostic& d : diags.all()) why = d.message;
    if (why.empty()) why = "it doesn't read as a member";
    return out;
  }
  return std::move(m->decls[1]->members);
}

DeclP decl_from(const std::string& text, std::string& why) {
  Diagnostics diags;
  auto m = parse_module("module edit\n\n" + text + "\n", 0, diags);
  if (!m || m->decls.size() != 2) {
    for (const Diagnostic& d : diags.all()) why = d.message;
    if (why.empty()) why = "it's one declaration";
    return nullptr;
  }
  return std::move(m->decls[1]);
}

// A member as fmt writes it, at no indent, its comments with it.
std::string member_text(const Decl& d) {
  Module m;
  auto kind = std::make_unique<Decl>();
  kind->kind = DK::Kind;
  kind->name = "K";
  kind->members.push_back(clone_decl(d));
  kind->members[0]->blank_before = false;
  m.decls.push_back(std::move(kind));
  std::string text = format_module(m);
  size_t open = text.find("kind K {\n");
  size_t close = text.rfind("\n}");
  if (open == std::string::npos || close == std::string::npos || close < open + 9) return "";
  std::string body = text.substr(open + 9, close - open - 9), out;
  size_t start = 0;
  while (start <= body.size()) {
    size_t end = body.find('\n', start);
    std::string line = body.substr(start, end == std::string::npos ? std::string::npos : end - start);
    out += (out.empty() ? "" : "\n") + (line.size() >= 2 ? line.substr(2) : line);
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return out;
}

std::string decl_text(const Decl& d) {
  Module m;
  m.decls.push_back(clone_decl(d));
  std::string text = format_module(m);
  while (!text.empty() && text.back() == '\n') text.pop_back();
  return text;
}

Decl* kind_named(Module& m, const std::string& name, size_t* index = nullptr) {
  for (size_t i = 0; i < m.decls.size(); i += 1) {
    Decl& d = *m.decls[i];
    if (d.name == name && (d.kind == DK::Kind || d.kind == DK::State)) {
      if (index != nullptr) *index = i;
      return &d;
    }
  }
  return nullptr;
}

bool named_anything(const Module& m, const std::string& name) {
  for (const DeclP& d : m.decls) {
    if (d->name == name && d->kind != DK::Use && d->kind != DK::Module) return true;
  }
  return false;
}

// Every expression, statement and member under a declaration, for a rename.
void each_part(Decl& d, const std::function<void(Expr&)>& on_expr, const std::function<void(Stmt&)>& on_stmt, const std::function<void(Decl&)>& on_decl) {
  std::function<void(Expr&)> ex = [&](Expr& e) {
    on_expr(e);
    for (ExprP& k : e.kids) ex(*k);
    for (ExprP& k : e.parts) ex(*k);
  };
  std::function<void(Block&)> block = [&](Block& b) {
    for (StmtP& s : b.stmts) {
      on_stmt(*s);
      for (ExprP* x : {&s->a, &s->b}) {
        if (*x) ex(**x);
      }
      for (FieldInit& f : s->fields) {
        if (f.value) ex(*f.value);
      }
      block(s->then_block);
      block(s->else_block);
    }
  };
  std::function<void(Decl&)> decl = [&](Decl& x) {
    on_decl(x);
    for (ExprP* e : {&x.value, &x.target, &x.cond, &x.every, &x.at, &x.else_value, &x.key, &x.off}) {
      if (*e) ex(**e);
    }
    for (FieldInit& f : x.fields) {
      if (f.value) ex(*f.value);
    }
    block(x.body);
    for (DeclP& m : x.members) decl(*m);
  };
  decl(d);
}

}  // namespace

bool is_table_op(const LJ& op) {
  const std::string name = text_of(op, "op");
  if (name == "set-field") return at(op, "key") == nullptr && at(op, "id") == nullptr;
  return name == "copy-as-custom" || name == "remove-kind" || name == "add-kind" || name == "reset-field" || name == "restore-field" || name == "rename";
}

Module* table_op_module(Project& project, const LJ& op, std::string& why) {
  const std::string name = text_of(op, "op");
  if (name == "add-kind") {
    const std::string mod = text_of(op, "module");
    for (auto& m : project.modules) {
      if (m->name == mod) return m.get();
    }
    why = "there's no module " + (mod.empty() ? std::string("named: add-kind takes \"module\"") : mod);
    return nullptr;
  }
  const std::string kind = text_of(op, name == "copy-as-custom" ? "from" : "kind");
  if (kind.empty()) {
    why = name + " names its kind by \"" + (name == "copy-as-custom" ? "from" : "kind") + "\"";
    return nullptr;
  }
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->name == kind && (d->kind == DK::Kind || d->kind == DK::State) && !d->hidden) return m.get();
    }
  }
  why = "there's no kind or state named " + kind + ": `molten table` lists them";
  return nullptr;
}

std::string apply_table_op(Module& m, const LJ& op, LJ& inverse, const std::string& level_path, std::string& level_text) {
  const std::string name = text_of(op, "op");
  std::string why;
  if (name == "copy-as-custom") {
    const std::string from = text_of(op, "from"), fresh = text_of(op, "name");
    size_t i = 0;
    Decl* base = kind_named(m, from, &i);
    if (base == nullptr) return "there's no kind or state " + from + " in " + m.name;
    if (!is_name(fresh)) return "copy-as-custom takes a \"name\" for the new kind, one word";
    if (named_anything(m, fresh)) return m.name + " already has a " + fresh;
    DeclP d = decl_from(std::string(base->kind == DK::Kind ? "kind " : "state ") + fresh + " from " + from + " {\n}", why);
    if (!d) return "the copy doesn't read as Molten: " + why;
    // A custom copy is extra unless it says otherwise, or its base is lighter than core: a core piece is one every
    // pipeline must build, and a cut target (the GBC's) builds only what its sections bring.
    const std::string word = text_of(op, "weight");
    if (!word.empty() && weight_level(word) < 0) return "\"weight\" is core, faithful, close, loose or extra";
    d->weight = !word.empty() ? weight_level(word) : base->weight > 0 ? base->weight : 4;
    d->need = base->need;
    d->blank_before = true;
    // After the base and the copies already made from it, so copies sit in the order they were made.
    size_t to = i + 1;
    while (to < m.decls.size() && m.decls[to]->base == from) to += 1;
    m.decls.insert(m.decls.begin() + long(to), std::move(d));
    inverse = obj({{"op", str("remove-kind")}, {"kind", str(fresh)}});
    return "";
  }
  if (name == "remove-kind") {
    const std::string kind = text_of(op, "kind");
    size_t i = 0;
    Decl* d = kind_named(m, kind, &i);
    if (d == nullptr) return "there's no kind or state " + kind + " in " + m.name;
    inverse = obj({{"op", str("add-kind")}, {"module", str(m.name)}, {"at", num(long(i))}, {"text", str(decl_text(*d))}, {"blank", boolean(d->blank_before)}});
    m.decls.erase(m.decls.begin() + long(i));
    return "";
  }
  if (name == "add-kind") {
    std::string text = text_of(op, "text");
    DeclP d = decl_from(text, why);
    if (!d || (d->kind != DK::Kind && d->kind != DK::State)) return "add-kind takes the \"text\" of one kind or state" + (why.empty() ? "" : ": " + why);
    if (named_anything(m, d->name)) return m.name + " already has a " + d->name;
    const LJ* place = at(op, "at");
    size_t to = place != nullptr && place->kind == LJ::Num ? size_t(std::max(0LL, std::atoll(place->text.c_str()))) : m.decls.size();
    to = std::min(to, m.decls.size());
    const LJ* blank = at(op, "blank");
    d->blank_before = blank == nullptr || blank->kind != LJ::Bool || blank->yes;
    inverse = obj({{"op", str("remove-kind")}, {"kind", str(d->name)}});
    m.decls.insert(m.decls.begin() + long(to), std::move(d));
    return "";
  }
  const std::string kind_name = text_of(op, "kind");
  Decl* k = kind_named(m, kind_name);
  if (k == nullptr) return "there's no kind or state " + kind_name + " in " + m.name;
  if (name == "rename") {
    const std::string fresh = text_of(op, "name"), old = k->name;
    if (!is_name(fresh)) return "rename takes the kind's new \"name\", one word";
    if (fresh == old) return "";
    if (named_anything(m, fresh)) return m.name + " already has a " + fresh;
    k->name = fresh;
    // What names the kind in its file: a `from`, a spawn, and a Tech value naming it, through the enum and every read.
    bool member = false;
    for (DeclP& d : m.decls) {
      if (d->kind != DK::TypeEnum) continue;
      for (std::string& n : d->names) {
        if (n == old) n = fresh, member = true;
      }
    }
    for (DeclP& d : m.decls) {
      if ((d->kind == DK::Kind || d->kind == DK::State) && d->base == old) d->base = fresh;
      // A target section's cut of the kind, and what derives from it there, are the same kind on that target.
      if (d->kind == DK::Target) {
        for (DeclP& x : d->members) {
          if (x->kind != DK::Kind && x->kind != DK::State) continue;
          if (x->name == old) x->name = fresh;
          if (x->base == old) x->base = fresh;
        }
      }
      each_part(
          *d, [&](Expr& e) { if (member && e.kind == EK::Name && e.text == old) e.text = fresh; },
          [&](Stmt& s) { if (s.kind == SK::Spawn && s.name == old) s.name = fresh; },
          [&](Decl& x) { if (x.kind == DK::SpawnEach && x.name == old) x.name = fresh; });
    }
    // The things the game's level places of it.
    if (!level_path.empty()) {
      bool ok = false;
      const std::string text = read_file(level_path, &ok);
      Level level;
      std::vector<LevelProblem> problems;
      if (ok && read_level(text, level, problems)) {
        bool any = false;
        for (LevelThing& t : level.things) {
          if (t.kind == old) t.kind = fresh, any = true;
          // A thing's parent (EU1) names its kind too.
          for (auto& f : t.parent.fields) {
            if (f.first == "kind" && f.second.text == old) f.second.text = fresh, any = true;
          }
        }
        // Written, then read back and written again: reading puts the things in the level's order, by kind then key.
        Level sorted;
        if (any && read_level(write_level(level), sorted, problems)) level_text = write_level(sorted);
      }
    }
    inverse = obj({{"op", str("rename")}, {"kind", str(fresh)}, {"name", str(old)}});
    return "";
  }
  const std::string field = text_of(op, "field");
  if (field.empty()) return name + " takes a \"field\"";
  if (name == "set-field") {
    std::string value;
    if (!value_text(at(op, "value"), value)) return "set-field takes a \"value\": Molten text, or a JSON number or bool";
    const std::string how_name = text_of(op, "how").empty() ? "set" : text_of(op, "how");
    const std::string how = how_op(how_name);
    if (how.empty()) return "\"how\" is set, add, mul or clamp";
    Decl* own = nullptr;
    for (DeclP& x : k->members) {
      if (is_field(*x) && x->name == field) own = x.get();
    }
    if (k->base.empty() || own != nullptr) {
      if (own == nullptr) return k->name + " has no field " + field + ": `molten table` lists its fields";
      if (how != "=") return k->name + " writes " + field + " itself, so set-field sets its value: an add, mul or clamp is for a value it inherits";
      if (!own->value) return field + " is " + (own->kind == DK::In ? "an in" : "a key") + ", set when a row is made: it has no value here";
      std::vector<DeclP> made = members_from("let x = " + value, why);
      if (made.size() != 1 || !made[0]->value) return "the value doesn't read as Molten: " + why;
      const std::string old = format_expr(*own->value);
      own->value = std::move(made[0]->value);
      LJ inv = obj({{"op", str("set-field")}, {"kind", str(k->name)}, {"field", str(field)}, {"value", str(old)}});
      inverse = inv;
      return "";
    }
    std::vector<DeclP> made = members_from(field + (how == "in" ? " in " : " " + how + " ") + value, why);
    if (made.size() != 1 || made[0]->kind != DK::Override) return "the value doesn't read as Molten: " + why;
    for (DeclP& x : k->members) {
      if (x->kind != DK::Override || x->name != field || x->how != how) continue;
      const std::string old = how == "in" ? format_expr(*x->value) + ".." + format_expr(*x->else_value) : format_expr(*x->value);
      x->value = std::move(made[0]->value);
      x->else_value = std::move(made[0]->else_value);
      inverse = obj({{"op", str("set-field")}, {"kind", str(k->name)}, {"field", str(field)}, {"how", str(how_name)}, {"value", str(old)}});
      return "";
    }
    // A new line: after this field's other overrides, else after the last override, else last.
    size_t to = k->members.size();
    bool after_field = false;
    for (size_t i = 0; i < k->members.size(); i += 1) {
      const Decl& x = *k->members[i];
      if (x.kind != DK::Override) continue;
      if (x.name == field) to = i + 1, after_field = true;
      else if (!after_field) to = i + 1;
    }
    k->members.insert(k->members.begin() + long(to), std::move(made[0]));
    inverse = obj({{"op", str("reset-field")}, {"kind", str(k->name)}, {"field", str(field)}, {"how", str(how_name)}});
    return "";
  }
  if (name == "reset-field") {
    if (k->base.empty()) return k->name + " doesn't start from another kind, so " + field + " has nothing to go back to";
    std::set<std::string> hows;
    const LJ* h = at(op, "how");
    if (h != nullptr && h->kind == LJ::Str) hows.insert(h->text);
    if (h != nullptr && h->kind == LJ::Arr) {
      for (const LJ& x : h->items) hows.insert(x.text);
    }
    for (const std::string& w : hows) {
      if (w != "whole" && how_op(w).empty()) return "\"how\" is set, add, mul, clamp or whole";
    }
    std::vector<LJ> lines;
    std::vector<size_t> drop;
    for (size_t i = 0; i < k->members.size(); i += 1) {
      const Decl& x = *k->members[i];
      const bool line = x.kind == DK::Override && x.name == field && (hows.empty() || hows.count(how_word(x.how)) != 0);
      const bool whole = is_field(x) && x.name == field && (hows.empty() || hows.count("whole") != 0);
      if (!line && !whole) continue;
      drop.push_back(i);
      lines.push_back(obj({{"at", num(long(i))}, {"text", str(member_text(x))}, {"blank", boolean(x.blank_before)}}));
    }
    for (auto it = drop.rbegin(); it != drop.rend(); ++it) k->members.erase(k->members.begin() + long(*it));
    inverse = obj({{"op", str("restore-field")}, {"kind", str(k->name)}, {"field", str(field)}, {"lines", arr(lines)}});
    return "";
  }
  if (name == "restore-field") {
    const LJ* lines = at(op, "lines");
    if (lines == nullptr || lines->kind != LJ::Arr) return "restore-field takes \"lines\": [{\"at\", \"text\"}]";
    std::vector<LJ> hows;
    for (const LJ& line : lines->items) {
      std::vector<DeclP> made = members_from(text_of(line, "text"), why);
      if (made.size() != 1) return "a line doesn't read as one member: " + why;
      if (made[0]->name != field) return "a line restores " + made[0]->name + ", not " + field;
      const LJ* place = line.find("at");
      size_t to = place != nullptr ? size_t(std::max(0LL, std::atoll(place->text.c_str()))) : k->members.size();
      const LJ* blank = line.find("blank");
      made[0]->blank_before = blank != nullptr && blank->kind == LJ::Bool && blank->yes;
      hows.push_back(str(made[0]->kind == DK::Override ? how_word(made[0]->how) : "whole"));
      k->members.insert(k->members.begin() + long(std::min(to, k->members.size())), std::move(made[0]));
    }
    if (hows.empty()) inverse = op;
    else inverse = obj({{"op", str("reset-field")}, {"kind", str(k->name)}, {"field", str(field)}, {"how", arr(hows)}});
    return "";
  }
  return "the table ops are copy-as-custom, remove-kind, add-kind, set-field, reset-field, restore-field and rename; \"" + name + "\" isn't one";
}

}  // namespace molten
