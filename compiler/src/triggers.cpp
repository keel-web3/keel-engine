// Triggers: what the checker reads in place of an `on`'s words, and the tools that list and edit them. See triggers.hpp.
#include "triggers.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "format.hpp"
#include "json.hpp"
#include "level.hpp"
#include "parser.hpp"
#include "tools.hpp"

namespace molten {

namespace fs = std::filesystem;

namespace {

std::string unquote(const std::string& s) { return s.size() >= 2 && s.front() == '"' ? s.substr(1, s.size() - 2) : s; }

// Every span in a piece made from text, set to the line it was made for, so a problem in it points at the trigger.
void respan(Expr& e, const Span& at);
void respan(TypeRef& t, const Span& at) {
  t.span = at;
  if (t.elem) respan(*t.elem, at);
  for (ExprP* x : {&t.low, &t.high, &t.step}) {
    if (*x) respan(**x, at);
  }
}
void respan(Expr& e, const Span& at) {
  e.span = at;
  for (ExprP& k : e.kids) respan(*k, at);
  for (ExprP& k : e.parts) respan(*k, at);
}
void respan(Block& b, const Span& at);
void respan(Stmt& s, const Span& at) {
  s.span = at;
  if (s.a) respan(*s.a, at);
  if (s.b) respan(*s.b, at);
  for (FieldInit& f : s.fields) {
    f.span = at;
    if (f.value) respan(*f.value, at);
  }
  respan(s.then_block, at);
  respan(s.else_block, at);
}
void respan(Block& b, const Span& at) {
  for (StmtP& s : b.stmts) respan(*s, at);
}
void respan(Decl& d, const Span& at) {
  d.span = d.extent = at;
  d.hidden = true;
  for (Param& p : d.params) {
    p.span = at;
    if (p.type) respan(*p.type, at);
  }
  if (d.type) respan(*d.type, at);
  if (d.ret) respan(*d.ret, at);
  for (ExprP* x : {&d.value, &d.cond, &d.every}) {
    if (*x) respan(**x, at);
  }
  respan(d.body, at);
  for (DeclP& m : d.members) respan(*m, at);
}

// A number as Molten reads an f64: the level's spelling, with a point when it has none.
std::string real(const std::string& n) { return n.find_first_of(".eE") == std::string::npos ? n + ".0" : n; }

// Whether (x, y) is in the region: a rect is x0 <= x < x1 and y0 <= y < y1; a polygon counts crossings of a ray to +x.
std::string region_test(const LevelRegion& r) {
  auto n = [](const LJ& v) { return real(v.text); };
  if (!r.polygon) {
    if (r.points.size() != 4) return "false";
    return "x >= " + n(r.points[0]) + " and x < " + n(r.points[2]) + " and y >= " + n(r.points[1]) + " and y < " + n(r.points[3]);
  }
  std::string out;
  for (size_t i = 0; i < r.points.size(); i += 1) {
    const LJ& a = r.points[i];
    const LJ& b = r.points[(i + 1) % r.points.size()];
    if (a.items.size() != 2 || b.items.size() != 2) return "false";
    const std::string xi = n(a.items[0]), yi = n(a.items[1]), xj = n(b.items[0]), yj = n(b.items[1]);
    const double dy = std::strtod(yj.c_str(), nullptr) - std::strtod(yi.c_str(), nullptr);
    if (dy == 0) continue;
    // The edge crosses y, and x is left of where it does: (x - xi) * dy against (y - yi) * dx, the side flipping with dy.
    std::string term = "((y > " + yi + ") != (y > " + yj + ") and (x - " + xi + ") * (" + yj + " - " + yi + ") " + (dy > 0 ? "<" : ">") + " (y - " + yi + ") * (" + xj + " - " + xi + "))";
    out = out.empty() ? term : "(" + out + " != " + term + ")";
  }
  return out.empty() ? "false" : out;
}

// The level's regions, from the module that names it, or none.
bool level_regions(const Project& project, std::vector<LevelRegion>& out, std::string& why) {
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind != DK::LevelFile) continue;
      const fs::path at = fs::path(project.files[size_t(m->file)].path).parent_path() / unquote(d->label);
      bool ok = false;
      const std::string text = read_file(at.string(), &ok);
      if (!ok) return why = "there's no level at " + at.string(), false;
      Level level;
      std::vector<LevelProblem> problems;
      if (!read_level(text, level, problems)) return why = "the level isn't molten-level@1", false;
      out = level.regions;
      return true;
    }
  }
  why = "the game has no `level` line, so it has no regions";
  return false;
}

const Decl* member_named(const Decl& kind, const std::string& name) {
  for (const DeclP& m : kind.members) {
    if (m->name == name && (m->kind == DK::Var || m->kind == DK::Let || m->kind == DK::In)) return m.get();
  }
  return nullptr;
}

// A hidden piece made from Molten text, every span on `at`.
std::vector<DeclP> hidden_decls(const std::string& text, const Span& at) {
  Diagnostics quiet;
  auto m = parse_module("module trigger\n" + text, at.file, quiet);
  std::vector<DeclP> out;
  if (!m) return out;
  for (DeclP& d : m->decls) {
    if (d->kind == DK::Module) continue;
    respan(*d, at);
    out.push_back(std::move(d));
  }
  return out;
}

}  // namespace

void lower_triggers(Project& project, Diagnostics& diags) {
  if (project.triggers_lowered) return;
  project.triggers_lowered = true;
  std::vector<LevelRegion> regions;
  std::string no_regions;
  bool have_regions = false, read = false;
  for (auto& m : project.modules) {
    std::set<std::string> tests;  // The region fns this module has.
    std::vector<DeclP> fns;
    for (DeclP& k : m->decls) {
      if (k->kind != DK::Kind) continue;
      // Each region a trigger in this kind tests, in the order first met, with where its rule goes.
      std::vector<std::string> order;
      std::map<std::string, std::vector<Decl*>> by_region;
      std::map<std::string, size_t> first;
      for (size_t i = 0; i < k->members.size(); i += 1) {
        Decl& on = *k->members[i];
        if (on.kind != DK::On) continue;
        if (on.trigger_off) {
          on.aside = true;
          continue;
        }
        if (on.region.empty()) {
          // `when C` on an event: the body runs only when C holds.
          if (on.cond) {
            auto s = std::make_unique<Stmt>();
            s->kind = SK::If;
            s->span = on.cond->span;
            s->a = std::move(on.cond);
            s->then_block.stmts = std::move(on.body.stmts);
            on.body.stmts.clear();
            on.body.stmts.push_back(std::move(s));
          }
          continue;
        }
        on.aside = true;
        if (!read) read = true, have_regions = level_regions(project, regions, no_regions);
        const std::string name = unquote(on.region);
        if (!have_regions) {
          diags.add(Code::MOL0804, on.span, "`on " + on.name + "(region " + on.region + ")`: " + no_regions);
          continue;
        }
        auto r = std::find_if(regions.begin(), regions.end(), [&](const LevelRegion& x) { return x.name == name; });
        if (r == regions.end()) {
          std::string have;
          for (const LevelRegion& x : regions) have += (have.empty() ? "" : ", ") + x.name;
          diags.add(Code::MOL0804, on.span, "the level has no region " + on.region + (have.empty() ? ": it has none" : ": it has " + have));
          continue;
        }
        if (member_named(*k, "x") == nullptr || member_named(*k, "y") == nullptr) {
          diags.add(Code::MOL0804, on.span, k->name + " has no `x` and `y` to be in a region by: a region event is for a kind with both");
          continue;
        }
        if (by_region.count(name) == 0) order.push_back(name), first[name] = i;
        by_region[name].push_back(&on);
      }
      // Per region: a flag for whether the row was inside after the last tick, and a rule that runs enter and leave.
      std::vector<std::pair<size_t, std::vector<DeclP>>> inserts;
      for (const std::string& name : order) {
        const LevelRegion& r = *std::find_if(regions.begin(), regions.end(), [&](const LevelRegion& x) { return x.name == name; });
        const Span at = by_region[name][0]->span;
        if (tests.insert(name).second) {
          for (DeclP& f : hidden_decls("fn level_region_" + name + "(x: f64, y: f64) -> bool {\n  return " + region_test(r) + "\n}\n", at)) fns.push_back(std::move(f));
        }
        std::vector<DeclP> made = hidden_decls("kind K {\n  var trigger_in_" + name + ": bool = false\n  rule trigger_region_" + name + " {\n    let trigger_now_" + name +
                                                   " = level_region_" + name + "(f64(x), f64(y))\n    if trigger_now_" + name + " and !trigger_in_" + name + " {\n    }\n    if !trigger_now_" + name +
                                                   " and trigger_in_" + name + " {\n    }\n    trigger_in_" + name + " = trigger_now_" + name + "\n  }\n}\n",
                                               at);
        if (made.size() != 1 || made[0]->members.size() != 2) continue;
        Decl& rule = *made[0]->members[1];
        for (Decl* on : by_region[name]) {
          Block& into = rule.body.stmts[on->name == "enter" ? 1 : 2]->then_block;
          for (StmtP& s : on->body.stmts) on->moved.push_back(s.get());
          on->moved_cond = on->cond.get();
          if (on->cond) {
            auto s = std::make_unique<Stmt>();
            s->kind = SK::If;
            s->span = on->cond->span;
            s->a = std::move(on->cond);
            s->then_block.stmts = std::move(on->body.stmts);
            on->body.stmts.clear();
            into.stmts.push_back(std::move(s));
          } else {
            for (StmtP& s : on->body.stmts) into.stmts.push_back(std::move(s));
            on->body.stmts.clear();
          }
        }
        inserts.push_back({first[name], std::move(made[0]->members)});
      }
      // In the kind, where its first trigger was, last first so the places hold.
      for (auto it = inserts.rbegin(); it != inserts.rend(); ++it) {
        for (DeclP& d : it->second) d->owner = nullptr;
        k->members.insert(k->members.begin() + long(it->first), std::make_move_iterator(it->second.begin()), std::make_move_iterator(it->second.end()));
      }
    }
    for (DeclP& f : fns) m->decls.push_back(std::move(f));
  }
  // What keel_level and level_set compare a new level's regions against.
  if (read && have_regions) {
    for (const LevelRegion& r : regions) {
      BuiltRegion b;
      b.name = r.name;
      b.polygon = r.polygon;
      for (const LJ& p : r.points) {
        if (p.kind == LJ::Arr) {
          for (const LJ& q : p.items) b.numbers.push_back(q.text);
        } else {
          b.numbers.push_back(p.text);
        }
      }
      project.built_regions.push_back(std::move(b));
    }
  }
}


}  // namespace molten
