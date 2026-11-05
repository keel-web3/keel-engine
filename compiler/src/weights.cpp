// Weights and `need`: the words, what each piece weighs, and the checks that read them like types. See weights.hpp.
#include "weights.hpp"
#include "ui_layer.hpp"

#include <algorithm>
#include <set>

#include "cameras.hpp"
#include "format.hpp"
#include "json.hpp"
#include "project.hpp"
#include "types.hpp"

namespace molten {

namespace {

const char* const kWords[] = {"core", "faithful", "close", "loose", "extra"};

}  // namespace

int weight_level(const std::string& word) {
  for (int i = 0; i < 5; i += 1) {
    if (word == kWords[i]) return i;
  }
  return -1;
}

const char* weight_word(int weight) { return weight >= 0 && weight < 5 ? kWords[weight] : ""; }

std::string weight_label(int weight) { return std::string(weight_word(weight)) + " (" + std::to_string(weight) + ")"; }

int tier_weight(const std::string& tier) {
  if (tier == "core") return 0;
  if (tier == "feature") return 1;
  if (tier == "detail") return 4;
  return -1;
}

std::string tier_text(const Decl& line) {
  if (!line.tier.empty()) return line.tier;
  int w = line.weight >= 0 ? line.weight : line.group != 0 ? line.group_weight : -1;
  if (w == 0) return "core";
  if (w == 1) return "feature";
  if (w == 4) return "detail";
  return w < 0 ? "core" : weight_word(w);
}

namespace {

int own_level(const Decl& d) {
  if (d.weight >= 0) return d.weight;
  if (d.group != 0 && d.group_weight >= 0) return d.group_weight;
  if (d.kind != DK::Tier && tier_weight(d.tier) >= 0) return tier_weight(d.tier);
  for (const DeclP& m : d.members) {
    if (m->kind == DK::Tier && tier_weight(m->tier) >= 0) return tier_weight(m->tier);
  }
  return -1;
}

}  // namespace

int line_weight(const Decl& line, const Decl& owner, int fallback) {
  int own = own_level(line);
  if (own >= 0) return own;
  int up = own_level(owner);
  return up >= 0 ? up : fallback;
}

bool weighs(DK kind) {
  switch (kind) {
    case DK::Fn: case DK::Kind: case DK::Rule: case DK::On: case DK::Recipe: case DK::Screen: case DK::State: case DK::Art:
    case DK::Part: case DK::Var: case DK::Let: case DK::Key: case DK::In: case DK::FaceField: case DK::Draw: case DK::Show:
    case DK::Table: case DK::List: case DK::Action: case DK::Const: case DK::TypeStruct: case DK::Space: case DK::SpawnEach:
      return true;
    default:
      return false;
  }
}

// --- What each piece weighs. ---

Weights::Weights(const Project& project) {
  fallback_ = project.weight_default.value;
  fallback_why_ = project.weight_default.why;
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind == DK::Target || d->kind == DK::Module || d->kind == DK::Use || d->kind == DK::StubModule) continue;
      walk(*d, nullptr);
    }
  }
}

void Weights::walk(const Decl& d, const Decl* parent) {
  parents_[&d] = parent;
  order_.push_back(&d);
  for (const DeclP& m : d.members) walk(*m, &d);
}

const Decl* Weights::parent(const Decl& d) const {
  auto it = parents_.find(&d);
  return it == parents_.end() ? nullptr : it->second;
}

Weights::Of Weights::of(const Decl& d) const {
  Of out;
  out.need = d.need || (d.group != 0 && d.group_need);
  if (d.weight >= 0) {
    out.weight = d.weight;
    out.from = "its own word";
    out.set_by = &d;
    return out;
  }
  if (d.group != 0 && d.group_weight >= 0) {
    out.weight = d.group_weight;
    out.from = "its group";
    out.set_by = &d;
    return out;
  }
  if (d.kind != DK::Tier && !d.tier.empty() && tier_weight(d.tier) >= 0) {
    out.weight = tier_weight(d.tier);
    out.from = "its tier clause";
    out.set_by = &d;
    return out;
  }
  for (const DeclP& m : d.members) {
    if (m->kind == DK::Tier && tier_weight(m->tier) >= 0) {
      out.weight = tier_weight(m->tier);
      out.from = "its tier line";
      out.set_by = &d;
      return out;
    }
  }
  if (const Decl* up = parent(d)) {
    Of above = of(*up);
    out.weight = above.weight;
    out.set_by = above.set_by;
    out.from = "inherited from " + path(*up);
    return out;
  }
  out.weight = fallback_;
  out.from = fallback_why_.empty() ? "the default" : fallback_why_;
  return out;
}

std::string Weights::path(const Decl& d) const {
  const Decl* up = parent(d);
  if (up == nullptr) return d.name;
  if (d.name.empty() || d.kind == DK::Draw || d.kind == DK::Show) return path(*up) + ": " + piece_header(d);
  return path(*up) + "." + d.name;
}

// --- MOL0526 and the shape of an else. ---

namespace {

class UseCheck {
 public:
  UseCheck(Project& p, Diagnostics& d) : p_(p), d_(d), w_(p) {}

  void run() {
    for (const Decl* d : w_.all()) piece(*d);
  }

 private:
  void piece(const Decl& d) {
    user_ = &d;
    user_weight_ = w_.of(d).weight;
    // A line with an `else` reads its main value only where that holds: elsewhere the else stands in.
    bool guarded = d.else_value && user_weight_ >= 1 && user_weight_ <= 3;
    if (d.value && !guarded && d.kind != DK::Fix) expr(*d.value);
    if (d.target && d.kind != DK::Fix) expr(*d.target);
    if (d.cond) expr(*d.cond);
    if (d.every) expr(*d.every);
    if (d.at) expr(*d.at);
    if (d.else_value) expr(*d.else_value);
    if (d.key) expr(*d.key);
    if (d.off) expr(*d.off);
    for (const FieldInit& f : d.fields) {
      if (f.value) expr(*f.value);
    }
    block(d.body);
    if ((d.kind == DK::Draw || d.kind == DK::Show) && d.else_value && d.value) else_shape(d);
  }

  void else_shape(const Decl& d) {
    const Type* main = d.value->type;
    const Type* alt = d.else_value->type;
    if (main == nullptr || alt == nullptr || main->kind == TK::Error || alt->kind == TK::Error || main == alt || main->name == alt->name) return;
    d_.add(Code::MOL0527, d.else_value->span, "this `else` gives " + alt->name + ", and what it stands in for gives " + main->name + ": a stand-in keeps the shape, so nothing else sees a difference");
  }

  void block(const Block& b) {
    for (const StmtP& s : b.stmts) stmt(*s);
  }

  void stmt(const Stmt& s) {
    if (s.kind == SK::Assign) {
      // What an assignment writes isn't a read, but an index into it is.
      const Expr* at = s.a.get();
      while (at != nullptr && (at->kind == EK::Field || at->kind == EK::Index)) {
        if (at->kind == EK::Index && at->kids.size() > 1) expr(*at->kids[1]);
        at = at->kids.empty() ? nullptr : at->kids[0].get();
      }
    } else if (s.a) {
      expr(*s.a);
    }
    if (s.b) expr(*s.b);
    for (const FieldInit& f : s.fields) {
      if (f.value) expr(*f.value);
    }
    block(s.then_block);
    block(s.else_block);
  }

  void expr(const Expr& e) {
    const Decl* used = e.decl;
    if (used == nullptr && e.kind == EK::Field && !e.kids.empty() && e.kids[0]->type != nullptr && e.kids[0]->type->kind == TK::Struct && e.kids[0]->type->decl != nullptr &&
        e.kids[0]->type->decl->kind == DK::TypeStruct) {
      for (const DeclP& f : e.kids[0]->type->decl->members) {
        if (f->name == e.text) used = f.get();
      }
    }
    if (used != nullptr) use(e, *used);
    for (const ExprP& k : e.kids) {
      if (k) expr(*k);
    }
    for (const ExprP& k : e.parts) {
      if (k) expr(*k);
    }
  }

  void use(const Expr& e, const Decl& used) {
    if (&used == user_ || !weighs(used.kind) || used.kind == DK::Table || used.kind == DK::List) return;
    // A piece's own parents hold it, whatever they weigh.
    for (const Decl* up = w_.parent(*user_); up != nullptr; up = w_.parent(*up)) {
      if (up == &used) return;
    }
    if (w_.parent(used) == nullptr && std::none_of(w_.all().begin(), w_.all().end(), [&](const Decl* d) { return d == &used; })) return;
    int weight = w_.of(used).weight;
    if (weight <= user_weight_) return;
    std::string used_path = w_.path(used);
    d_.add(Code::MOL0526, e.span, "`" + w_.path(*user_) + "` is " + weight_label(user_weight_) + " and reads `" + used_path + "`, which is " + weight_label(weight) +
                                      ": a pipeline may swap or drop it");
    p_.weight_uses.push_back({e.span, used_path});
  }

  Project& p_;
  Diagnostics& d_;
  Weights w_;
  const Decl* user_ = nullptr;
  int user_weight_ = 0;
};

void writes_of(const Block& b, std::set<std::string>& out) {
  for (const StmtP& s : b.stmts) {
    if (s->kind == SK::Assign && s->a) {
      const Expr* at = s->a.get();
      while (at->kind == EK::Field || at->kind == EK::Index) {
        if (at->kids.empty()) break;
        at = at->kids[0].get();
      }
      out.insert(at->text);
    }
    writes_of(s->then_block, out);
    writes_of(s->else_block, out);
  }
}

}  // namespace

void check_weights(Project& project, Diagnostics& diags) { UseCheck(project, diags).run(); }

std::string shape_of(const Decl& d) {
  auto params = [&] {
    std::string out = "(";
    for (size_t i = 0; i < d.params.size(); i += 1) out += (i > 0 ? ", " : "") + d.params[i].name + (d.params[i].type ? ": " + format_type(*d.params[i].type) : "");
    return out + ")";
  };
  switch (d.kind) {
    case DK::Fn:
      return params() + (d.ret ? " -> " + format_type(*d.ret) : "");
    case DK::Recipe:
    case DK::On:
    case DK::Action:
      return params();
    case DK::Var:
    case DK::Key:
    case DK::In:
    case DK::FaceField:
    case DK::Const:
      return d.type ? format_type(*d.type) : "";
    case DK::Kind:
    case DK::State:
    case DK::Screen:
    case DK::TypeStruct: {
      std::vector<std::string> fields;
      for (const DeclP& m : d.members) {
        if ((m->kind == DK::Var || m->kind == DK::Key || m->kind == DK::In || m->kind == DK::FaceField) && m->type) fields.push_back(m->name + ": " + format_type(*m->type));
      }
      std::sort(fields.begin(), fields.end());
      std::string out = "{";
      for (size_t i = 0; i < fields.size(); i += 1) out += (i > 0 ? ", " : " ") + fields[i];
      return out + (fields.empty() ? "}" : " }");
    }
    case DK::Rule: {
      std::set<std::string> writes;
      writes_of(d.body, writes);
      std::string out = "writes";
      for (const std::string& w : writes) out += " " + w;
      return out;
    }
    default:
      return "";
  }
}

// --- fmt --weights. ---

namespace {

int rewrite_in(std::vector<DeclP>& decls) {
  int count = 0;
  for (DeclP& d : decls) {
    if (d->kind == DK::Target) {
      count += rewrite_in(d->members);
      continue;
    }
    // A clause on a draw, show, table or list line.
    if (d->kind != DK::Tier && !d->tier.empty() && tier_weight(d->tier) >= 0 && d->weight < 0) {
      d->weight = tier_weight(d->tier);
      d->weight_span = d->tier_span;
      d->tier.clear();
      count += 1;
    }
    // A member line: the word goes on the piece, and the line goes, with its comments on what follows.
    for (size_t i = 0; i < d->members.size(); i += 1) {
      Decl& m = *d->members[i];
      if (m.kind != DK::Tier || tier_weight(m.tier) < 0) continue;
      if (d->weight < 0) d->weight = tier_weight(m.tier);
      std::vector<Comment> keep = m.leading;
      if (!m.trailing.empty()) keep.push_back(Comment{m.trailing, m.span.line, true, false});
      bool blank = m.blank_before;
      d->members.erase(d->members.begin() + long(i));
      if (i < d->members.size()) {
        Decl& next = *d->members[i];
        next.leading.insert(next.leading.begin(), keep.begin(), keep.end());
        if (!keep.empty()) next.blank_before = next.blank_before || blank;
      } else {
        d->closing.insert(d->closing.begin(), keep.begin(), keep.end());
      }
      count += 1;
      i -= 1;
    }
    count += rewrite_in(d->members);
  }
  return count;
}

}  // namespace

int rewrite_weights(Module& module) { return rewrite_in(module.decls); }

}  // namespace molten

// --- The support grid. ---

#include <cstdio>

#include "check.hpp"
#include "determinism.hpp"
#include "lower_c.hpp"
#include "parser.hpp"
#include "project_file.hpp"
#include "target.hpp"
#include "targets.hpp"
#include "tools.hpp"

namespace molten {

namespace {

const char* what_word(const Decl& d) {
  switch (d.kind) {
    case DK::Kind: return "kind";
    case DK::State: return "state";
    case DK::Screen: return "screen";
    case DK::Recipe: return "recipe";
    case DK::Fn: return "fn";
    case DK::Const: return "const";
    case DK::TypeStruct: return "type";
    case DK::FaceField: return "field";
    case DK::Rule: return "rule";
    case DK::On: return "on";
    case DK::Action: return "action";
    case DK::Draw: return "draw";
    case DK::Show: return "show";
    case DK::Art: return "art";
    case DK::Part: return "part";
    case DK::Var: return "var";
    case DK::Let: return "let";
    case DK::Key: return "key";
    case DK::In: return "in";
    case DK::Table: return "table";
    case DK::List: return "list";
    case DK::Space: return "space";
    default: return "piece";
  }
}

bool says_own(const Decl& d) { return d.weight >= 0 || d.need || (d.group != 0 && (d.group_weight >= 0 || d.group_need)); }

// The pieces the grid lists: the game's kinds, states and screens with what they do, and anything that says a word.
bool is_row(const Decl& d, const Weights& w) {
  const Decl* up = w.parent(d);
  bool actor = d.kind == DK::Kind || d.kind == DK::State || d.kind == DK::Screen;
  if (up == nullptr) return actor || says_own(d);
  bool action = d.kind == DK::Rule || d.kind == DK::On || d.kind == DK::Action || d.kind == DK::Draw || d.kind == DK::Show || d.kind == DK::Art || d.kind == DK::Part ||
                d.kind == DK::Table || d.kind == DK::List;
  return action || says_own(d);
}

const Decl* top_of(const Weights& w, const Decl& d) {
  const Decl* at = &d;
  while (w.parent(*at) != nullptr) at = w.parent(*at);
  return at;
}

bool inside(const Span& s, const Span& extent) {
  if (s.file != extent.file) return false;
  if (s.line < extent.line || s.line > extent.end_line) return false;
  return true;
}

bool uses_reals(const Expr& e) {
  if (e.type != nullptr && (e.type->kind == TK::Float || e.type->kind == TK::FloatLit)) return true;
  for (const ExprP& k : e.kids) {
    if (k && uses_reals(*k)) return true;
  }
  return false;
}

bool uses_reals(const Block& b) {
  for (const StmtP& s : b.stmts) {
    if ((s->a && uses_reals(*s->a)) || (s->b && uses_reals(*s->b)) || uses_reals(s->then_block) || uses_reals(s->else_block)) return true;
  }
  return false;
}

bool uses_reals(const Decl& d) {
  for (const Param& p : d.params) {
    if (p.resolved != nullptr && p.resolved->kind == TK::Float) return true;
  }
  if (d.vtype != nullptr && d.vtype->kind == TK::Float) return true;
  if ((d.value && uses_reals(*d.value)) || uses_reals(d.body)) return true;
  for (const DeclP& m : d.members) {
    if (uses_reals(*m)) return true;
  }
  return false;
}

struct Found {
  const Project* project = nullptr;
  std::vector<Diagnostic> problems;
  std::vector<std::string> files;
};

// The decl in a build with this path, found by walking it the same way.
const Decl* find_path(const Weights& w, const std::string& path) {
  for (const Decl* d : w.all()) {
    if (w.path(*d) == path) return d;
  }
  return nullptr;
}

std::string file_of(const Project& p, int file) { return file >= 0 && size_t(file) < p.files.size() ? p.files[size_t(file)].path : ""; }

}  // namespace

std::vector<const TargetProfile*> enabled_pipelines(const std::vector<std::string>& paths, const std::string& only, bool& from_project) {
  std::vector<const TargetProfile*> out;
  from_project = false;
  auto add = [&](const TargetProfile* t) {
    if (t != nullptr && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
  };
  if (!only.empty()) {
    add(target_list().find(only));
    return out;
  }
  ProjectFile layout = find_project_file(paths.empty() ? "." : paths[0]);
  if (layout.found && layout.error.empty() && !layout.targets.empty()) {
    from_project = true;
    for (const ProjectTarget& want : layout.targets) {
      for (const TargetProfile* t : machines_named(want.name)) add(t);
    }
    return out;
  }
  // No molten.json targets: the machines the sections name, as `check` plays them.
  set_active_section("");
  Project project;
  Diagnostics quiet;
  if (!load_project(paths, project, quiet)) return out;
  for (const std::string& name : targets_in(project)) add(target_list().find(name));
  return out;
}

// The files whose pieces are this game's: what the entry asks for and what it uses, never through `stubs`, which reaches
// back into other games for their types. The same walk apply_target makes for the sections a build takes.
std::set<int> own_files(const Project& project) {
  std::set<int> files;
  std::set<const Module*> seen;
  std::vector<const Module*> walk;
  for (const auto& m : project.modules) {
    if (project.files[size_t(m->file)].requested) walk.push_back(m.get());
  }
  while (!walk.empty()) {
    const Module* at = walk.back();
    walk.pop_back();
    if (!seen.insert(at).second) continue;
    files.insert(at->file);
    for (const DeclP& d : at->decls) {
      if (d->kind != DK::Use) continue;
      for (const auto& m : project.modules) {
        if (m->name == d->name && m->name != "stubs") walk.push_back(m.get());
      }
    }
  }
  return files;
}

SupportGrid support_grid(const std::vector<std::string>& paths, const std::vector<const TargetProfile*>& pipelines, bool lower) {
  SupportGrid grid;
  grid.entry = paths.empty() ? "" : paths[0];
  set_active_section("");
  set_bare_build(false);
  Project base;
  Diagnostics base_diags;
  if (!load_project(paths, base, base_diags)) return grid;
  check_project(base, base_diags);
  grid.loaded = true;
  grid.ui = on_ui_layer(base);
  if (grid.ui) grid.kit = kit_support_inputs(base);
  // A game that doesn't compile has no grid: what check says of it is the answer. A use of a less essential piece
  // (MOL0526) still compiles, and the grid is what names the pipelines it's swapped or dropped on.
  for (auto& item : visible(base, base_diags)) {
    if (item.first.code != Code::MOL0526) grid.errors.push_back(item);
  }
  if (!grid.errors.empty()) return grid;
  ProjectFile layout = find_project_file(paths.empty() ? "." : paths[0]);
  Weights w(base);
  std::vector<const Decl*> decls;
  std::set<int> own = own_files(base);
  for (const Decl* d : w.all()) {
    if (!is_row(*d, w)) continue;
    if (own.count(d->span.file) == 0) continue;  // Another game's, reached only through stubs.
    // A piece of another module the game only uses through a path isn't its own to report.
    if (size_t(d->span.file) >= base.files.size() || base.files[size_t(d->span.file)].external) continue;
    Weights::Of of = w.of(*d);
    SupportRow row;
    row.path = w.path(*d);
    row.what = what_word(*d);
    row.file = file_of(base, d->span.file);
    row.line = d->span.line;
    row.weight = of.weight;
    row.need = of.need;
    row.from = of.from;
    row.span = d->span;
    grid.rows.push_back(row);
    decls.push_back(d);
  }
  const CameraPlan cams = camera_plan(base, nullptr);
  std::vector<bool> own_section;  // Whether each pipeline's build takes a section of its machine alone.
  for (const TargetProfile* t : pipelines) {
    SupportPipeline pipe;
    pipe.id = t->id;
    pipe.label = t->label;
    pipe.cls = t->cls;
    if (cams.any()) pipe.cameras = camera_support_json(cams, t->cls);
    const TargetClass* cls = find_class(t->cls);
    pipe.cut = cls != nullptr && !cls->cut.empty();
    WeightDefault wd = weight_default_for(layout, t);
    pipe.weight_default = wd.value;
    pipe.weight_from = wd.from;
    pipe.weight_why = wd.why;
    set_active_section(t->id);
    Project cut;
    Diagnostics found;
    if (load_project(paths, cut, found)) check_project(cut, found);
    found.sort();
    for (const Diagnostic& d : found.all()) {
      if (d.code == Code::MOL0526) continue;  // A use the base check already reports, once.
      pipe.problems.push_back(d);
      pipe.problem_files.push_back(file_of(cut, d.span.file));
    }
    pipe.sections = cut.sections;
    own_section.push_back(std::any_of(cut.layers.begin(), cut.layers.end(), [](const SectionUse& u) { return u.layer == "machine"; }));
    pipe.reached = !pipe.cut || cut.cut;
    pipe.checked = pipe.problems.empty();
    pipe.lowered_from = pipe.problems.size();
    if (lower && pipe.cut && pipe.reached && pipe.checked) {
      LoweredC c = lower_c(cut, {});
      pipe.lowered = true;
      for (const CProblem& p : c.problems) {
        pipe.problems.push_back(Diagnostic{p.code, p.span, p.message});
        pipe.problem_files.push_back(file_of(cut, p.span.file));
      }
    }
    // The shared game alone on this machine, to see whether a `need` part was needed.
    Project alone;
    Diagnostics alone_found;
    bool any_need = std::any_of(grid.rows.begin(), grid.rows.end(), [](const SupportRow& r) { return r.need; });
    if (any_need && !pipe.cut) {
      set_bare_build(true);
      if (load_project(paths, alone, alone_found)) check_project(alone, alone_found);
      set_bare_build(false);
    }
    Weights cw(cut);
    // A cut holds only what its whole pieces reach and its sheets bake: anything else isn't in its build.
    std::set<const Decl*> held;
    if (pipe.cut && pipe.reached) held = reach_cut(cut);
    for (size_t r = 0; r < grid.rows.size(); r += 1) {
      const SupportRow& row = grid.rows[r];
      const Decl& d = *decls[r];
      SupportCell cell;
      Weights::Of of = w.of(d);
      cell.weight = of.set_by == nullptr ? pipe.weight_default : of.weight;
      int weight = cell.weight;
      bool need = row.need;
      const Decl* top = top_of(w, d);
      bool member = top != &d;
      auto problem_in = [&](const Span& extent, const Project& in) -> int {
        for (size_t i = 0; i < pipe.problems.size(); i += 1) {
          Span at = pipe.problems[i].span;
          if (pipe.problem_files[i] != file_of(in, extent.file)) continue;
          at.file = extent.file;
          if (inside(at, extent)) return int(i);
        }
        return -1;
      };
      auto at_part = [&](const SectionPart& part, const char* outcome, const std::string& why) {
        cell.outcome = outcome;
        cell.section = part.section;
        cell.file = file_of(cut, part.span.file);
        cell.line = part.span.line;
        cell.part = part.span;
        cell.why = why;
      };
      auto fail = [&](const std::string& code, const std::string& why) {
        cell.outcome = "failed";
        cell.code = code;
        cell.why = why;
      };
      const SectionPart* own = nullptr;
      const SectionPart* whole = nullptr;
      for (const SectionPart& part : cut.parts) {
        if (part.path == row.path) own = &part;
        if (member && part.whole && part.path == top->name) whole = &part;
      }
      if (!member && own != nullptr && own->whole) whole = own;
      std::string label = t->label;
      std::string where = pipe.cut ? class_section(t->cls) : t->id;
      if (!pipe.reached) {
        std::string why = "nothing of this game reaches " + label + ": it has no `target " + where + "` section (or `target " + t->id + "` for it alone) (MOL0516)";
        if (weight == 0 || need) fail("MOL0516", why);
        else cell.outcome = "dropped", cell.why = why;
      } else if (own != nullptr && !own->whole) {
        // A section's own version of this piece.
        bool runs = false;
        if (need && !pipe.cut) {
          runs = true;
          for (const Diagnostic& p : alone_found.all()) {
            Span at = p.span;
            if (file_of(alone, p.span.file) == row.file && (at.file = d.extent.file, inside(at, d.extent))) runs = false;
          }
        }
        at_part(*own, need ? "custom" : "hybrid", std::string(need ? "its `need` part" : "a section's version") + ", in `target " + own->section + "`" + (runs ? "; the shared one already runs here (MOL0732)" : ""));
        cell.shared_runs = runs;
      } else if (whole != nullptr) {
        // A whole cut: the section's piece is a design of its own, and stands in for every member.
        const Decl* mine = member ? find_path(cw, row.path) : nullptr;
        // What its build can't hold of the section's own piece stops that build, as it stops fit and build.
        const Decl* written = member ? mine : find_path(cw, row.path);
        int at = written != nullptr ? problem_in(written->extent, cut) : -1;
        if (at >= 0) {
          const Diagnostic& p = pipe.problems[size_t(at)];
          std::string why = label + " can't build `" + top->name + " whole` in `target " + whole->section + "`: " + p.message + " (" + catalog_entry(p.code).name + ")";
          cell.file = file_of(cut, p.span.file);
          cell.line = p.span.line;
          // A lowering problem stops the build whatever the piece weighs: nothing drops it on the way.
          if (weight == 4 && !need && size_t(at) < pipe.lowered_from) cell.outcome = "dropped", cell.why = why;
          else fail(need ? "MOL0525" : catalog_entry(p.code).name, why);
        } else if (!member) {
          at_part(*whole, need ? "custom" : "hybrid", std::string(need ? "its `need` part" : "a section's version, a design of its own") + ": `" + top->name + " whole` in `target " + whole->section + "`");
        } else if (mine != nullptr) {
          at_part(*whole, need ? "custom" : "hybrid", std::string(need ? "its `need` part" : "a section's version") + ", in `" + top->name + " whole` in `target " + whole->section + "`");
          cell.file = file_of(cut, mine->span.file);
          cell.line = mine->span.line;
        } else if (need) {
          fail("MOL0525", "`" + top->name + " whole` in `target " + whole->section + "` has no `" + d.name + "`, and it's `need`: give it a part of the same shape");
        } else if (weight == 4) {
          cell.outcome = "dropped";
          cell.why = "extra (4), and `" + top->name + " whole` in `target " + whole->section + "` leaves it out";
        } else {
          at_part(*whole, "hybrid", "`" + top->name + " whole` in `target " + whole->section + "` stands in for all of " + top->name + ", a design of its own");
        }
      } else if (pipe.cut && (top->kind == DK::Kind || top->kind == DK::State || top->kind == DK::Screen)) {
        // A cartridge holds only what its sections bring whole.
        std::string why = label + " builds only what its sections bring whole, and `" + top->name + "` isn't one: write `" + what_word(*top) + " " + top->name + " whole` in `target " + t->id + "`";
        if (need) fail("MOL0525", why);
        else if (weight == 0) fail("MOL0524", why);
        else cell.outcome = "dropped", cell.why = why;
      } else if (pipe.cut && d.kind == DK::Recipe) {
        const SpriteFix* sheet = nullptr;
        for (const SpriteFix& s : cut.sprites) {
          if (s.recipe == d.name) sheet = &s;
        }
        if (sheet != nullptr) {
          cell.outcome = need ? "custom" : "hybrid";
          cell.file = file_of(cut, sheet->span.file);
          cell.line = sheet->span.line;
          cell.why = "baked at build time as a sheet: view " + sheet->view + ", " + std::to_string(sheet->size) + " pixels, " + std::to_string(sheet->colours) + " colours";
        } else if (need) {
          fail("MOL0525", label + " can't run a recipe, and nothing bakes this one: add `fix " + d.name + "(...).art view: ...` to `target " + t->id + "`");
        } else {
          // A cartridge can't run a recipe, so one nothing bakes isn't in its build.
          cell.outcome = "dropped";
          cell.why = "nothing in " + label + "'s build bakes it: no `fix " + d.name + "(...).art` line reaches it";
        }
      } else if (pipe.cut && pipe.reached && !need && held.count(find_path(cw, row.path)) == 0) {
        // Not reached: nothing its sections bring whole calls it, so the cut leaves it out, as it does an unused var.
        cell.outcome = "dropped";
        cell.why = "nothing in " + label + "'s build calls it: no piece its sections bring whole reaches `" + row.path + "`";
      } else {
        int at = problem_in(d.extent, base);
        if (at >= 0) {
          const Diagnostic& p = pipe.problems[size_t(at)];
          std::string why = label + " can't run it: " + p.message + " (" + catalog_entry(p.code).name + ")";
          if (p.code == Code::MOL0516 && weight >= 1 && weight <= 3 && (d.kind == DK::Var || d.kind == DK::Let || d.kind == DK::Key || d.kind == DK::In || d.kind == DK::FaceField)) {
            why += "; TODO(M9): a close lowering for weights 1 to 3 comes with the `type` lines";
          }
          if (weight == 4 && !need && size_t(at) < pipe.lowered_from) cell.outcome = "dropped", cell.why = why;
          else fail(need ? "MOL0525" : catalog_entry(p.code).name, why);
        } else if (need && pipe.cut && uses_reals(d)) {
          fail("MOL0525", label + " holds real numbers only as fixed point, and `need` says that isn't enough: give it a part in `target " + t->id + "`");
        } else {
          cell.outcome = "exact";
          cell.why = "runs as written";
        }
      }
      grid.rows[r].cells.push_back(cell);
    }
    grid.pipelines.push_back(pipe);
  }
  // What decides each pipeline: the same source and the same sections give the same build, within a class. A machine
  // that takes its own section is decided alone, and so is each of a class whose other machines here take different
  // sections (a group that reaches only some of them).
  for (size_t p = 0; p < grid.pipelines.size(); p += 1) {
    SupportPipeline& pipe = grid.pipelines[p];
    const TargetClass* cls = find_class(pipe.cls);
    bool shared = !own_section[p] && cls != nullptr;
    for (size_t q = 0; q < grid.pipelines.size() && shared; q += 1) {
      if (grid.pipelines[q].cls == pipe.cls && !own_section[q] && grid.pipelines[q].sections != pipe.sections) shared = false;
    }
    std::string section = class_section(pipe.cls);
    pipe.group = !shared ? pipe.id : section.empty() ? pipe.cls : section;
    pipe.group_label = shared ? cls->label : pipe.label;
    pipe.group_from = pipe.sections.empty() ? "the shared game" : "target " + pipe.sections.back();
  }
  set_active_section("");
  return grid;
}

std::vector<std::pair<Diagnostic, std::string>> grid_problems(const SupportGrid& grid, bool lint) {
  std::vector<std::pair<Diagnostic, std::string>> out;
  // A pipeline nothing reaches: one problem for it, at the first core piece.
  for (size_t p = 0; p < grid.pipelines.size() && !lint; p += 1) {
    const SupportPipeline& pipe = grid.pipelines[p];
    if (pipe.reached || !pipe.checked) continue;
    for (const SupportRow& row : grid.rows) {
      if (row.cells[p].outcome != "failed") continue;
      out.push_back({Diagnostic{Code::MOL0524, row.span, "`" + row.path + "` is " + weight_label(row.cells[p].weight) + ", and " + row.cells[p].why}, row.file});
      break;
    }
  }
  for (const SupportRow& row : grid.rows) {
    std::string needs, unmet;
    for (size_t p = 0; p < grid.pipelines.size(); p += 1) {
      const SupportPipeline& pipe = grid.pipelines[p];
      const SupportCell& cell = row.cells[p];
      if (!pipe.checked || !pipe.reached) continue;
      if (lint) {
        if (cell.shared_runs) {
          Diagnostic d{Code::MOL0732, cell.part, "`" + row.path + "`'s part in `target " + cell.section + "` is for " + pipe.label + ", which already runs the shared one exactly"};
          out.push_back({d, cell.file});
        }
        continue;
      }
      if (cell.outcome != "failed") continue;
      // A member of a piece that failed whole says nothing more.
      bool owner_failed = false;
      for (const SupportRow& other : grid.rows) {
        if (&other != &row && row.path.rfind(other.path, 0) == 0 && row.path.size() > other.path.size() && (row.path[other.path.size()] == '.' || row.path[other.path.size()] == ':') &&
            other.cells[p].outcome == "failed" && other.cells[p].code == cell.code) {
          owner_failed = true;
        }
      }
      if (owner_failed) continue;
      // Missing on every enabled machine of a class, the fix is the class's section; on one, that machine's.
      std::string why = cell.why;
      std::string section = class_section(pipe.cls);
      std::string mine = "`target " + pipe.id + "`";
      if (!section.empty() && why.find(mine) != std::string::npos) {
        int of_class = 0, failed = 0;
        for (size_t q = 0; q < grid.pipelines.size(); q += 1) {
          const SupportPipeline& other = grid.pipelines[q];
          if (other.cls != pipe.cls || !other.checked || !other.reached) continue;
          of_class += 1;
          if (row.cells[q].outcome == "failed" && row.cells[q].code == cell.code) failed += 1;
        }
        if (of_class > 1 && failed == of_class) why.replace(why.find(mine), mine.size(), "`target " + section + "`");
      }
      if (cell.code == "MOL0525") needs += std::string(needs.empty() ? "" : "; ") + pipe.id + ": " + why;
      else if (cell.weight == 0 && cell.code == "MOL0524") unmet += std::string(unmet.empty() ? "" : "; ") + pipe.id + ": " + why;
    }
    if (!needs.empty()) out.push_back({Diagnostic{Code::MOL0525, row.span, "`" + row.path + "` is `need`, and no part stands in for it on " + needs}, row.file});
    if (!unmet.empty()) out.push_back({Diagnostic{Code::MOL0524, row.span, "`" + row.path + "` is core (0), and it doesn't happen on " + unmet}, row.file});
  }
  // What a cut's lowering can't hold stops its build, so check says it too, at the same line and in the same words.
  for (size_t p = 0; p < grid.pipelines.size() && !lint; p += 1) {
    const SupportPipeline& pipe = grid.pipelines[p];
    if (!pipe.checked || !pipe.reached) continue;
    for (size_t i = pipe.lowered_from; i < pipe.problems.size(); i += 1) {
      const Diagnostic& d = pipe.problems[i];
      auto same = [&](const std::pair<Diagnostic, std::string>& x) { return x.second == pipe.problem_files[i] && x.first.code == d.code && x.first.message == d.message && x.first.span.line == d.span.line && x.first.span.col == d.span.col; };
      if (std::none_of(out.begin(), out.end(), same)) out.push_back({d, pipe.problem_files[i]});
    }
  }
  return out;
}

void name_pipelines(const SupportGrid& grid, const Project& project, std::vector<std::pair<Diagnostic, std::string>>& items) {
  for (auto& [d, file] : items) {
    if (d.code != Code::MOL0526) continue;
    std::string used;
    for (const WeightUse& u : project.weight_uses) {
      if (u.at.file == d.span.file && u.at.line == d.span.line && u.at.col == d.span.col) used = u.used;
    }
    std::string where;
    for (const SupportRow& row : grid.rows) {
      if (row.path != used) continue;
      for (size_t p = 0; p < grid.pipelines.size(); p += 1) {
        const std::string& o = row.cells[p].outcome;
        if (o == "hybrid" || o == "dropped" || o == "custom") where += std::string(where.empty() ? "" : ", ") + grid.pipelines[p].id + " (" + o + ")";
      }
    }
    size_t cut = d.message.rfind(": a pipeline may swap or drop it");
    if (cut == std::string::npos) continue;
    d.message = d.message.substr(0, cut) + (where.empty() ? ": no enabled pipeline swaps or drops it yet, and any may" : ": it's swapped or dropped on " + where);
  }
}

std::string support_json(const SupportGrid& grid) {
  std::string out = "{\"schema\":\"molten-support@1\",\"entry\":" + json_string(base_name(grid.entry)) + ",\"levels\":[";
  for (int i = 0; i < 5; i += 1) out += std::string(i > 0 ? "," : "") + "{\"word\":" + json_string(weight_word(i)) + ",\"weight\":" + std::to_string(i) + "}";
  out += "],\"pipelines\":[";
  for (size_t p = 0; p < grid.pipelines.size(); p += 1) {
    const SupportPipeline& pipe = grid.pipelines[p];
    std::map<std::string, int> counts = {{"exact", 0}, {"hybrid", 0}, {"custom", 0}, {"dropped", 0}, {"failed", 0}};
    for (const SupportRow& row : grid.rows) counts[row.cells[p].outcome] += 1;
    out += std::string(p > 0 ? "," : "") + "\n{\"id\":" + json_string(pipe.id) + ",\"label\":" + json_string(pipe.label) + ",\"class\":" + json_string(pipe.cls) +
           ",\"cut\":" + (pipe.cut ? "true" : "false") + ",\"reached\":" + (pipe.reached ? "true" : "false") + ",\"checked\":" + (pipe.checked ? "true" : "false") +
           ",\"lowered\":" + (pipe.lowered ? "true" : "false") + ",\"weight\":{\"word\":" + json_string(weight_word(pipe.weight_default)) + ",\"weight\":" +
           std::to_string(pipe.weight_default) + ",\"from\":" + json_string(pipe.weight_from) + ",\"why\":" + json_string(pipe.weight_why) + "},\"group\":{\"name\":" +
           json_string(pipe.group) + ",\"label\":" + json_string(pipe.group_label) + ",\"from\":" + json_string(pipe.group_from) + "},\"sections\":[";
    for (size_t i = 0; i < pipe.sections.size(); i += 1) out += std::string(i > 0 ? "," : "") + json_string(pipe.sections[i]);
    out += "]";
    if (grid.ui) {
      std::string ui = ui_support_json(pipe.cls);
      const std::string kit = ui_kit_support_json(pipe.cls, grid.kit);
      if (!kit.empty()) ui.insert(ui.size() - 1, kit);
      out += ",\"ui\":" + ui;
    }
    out += ",\"counts\":{";
    bool first = true;
    for (const char* o : {"exact", "hybrid", "custom", "dropped", "failed"}) {
      out += std::string(first ? "" : ",") + json_string(o) + ":" + std::to_string(counts[o]);
      first = false;
    }
    out += "},\"problems\":[";
    for (size_t i = 0; i < pipe.problems.size(); i += 1) {
      const Diagnostic& d = pipe.problems[i];
      out += std::string(i > 0 ? "," : "") + "{\"code\":" + json_string(catalog_entry(d.code).name) + ",\"file\":" + json_string(base_name(pipe.problem_files[i])) +
             ",\"line\":" + std::to_string(d.span.line) + ",\"message\":" + json_string(d.message) + "}";
    }
    out += "]";
    if (!pipe.cameras.empty()) out += ",\"cameras\":" + pipe.cameras;
    out += "}";
  }
  out += "],\n\"rows\":[";
  for (size_t r = 0; r < grid.rows.size(); r += 1) {
    const SupportRow& row = grid.rows[r];
    out += std::string(r > 0 ? "," : "") + "\n{\"path\":" + json_string(row.path) + ",\"what\":" + json_string(row.what) + ",\"file\":" + json_string(base_name(row.file)) +
           ",\"line\":" + std::to_string(row.line) + ",\"weight\":" + std::to_string(row.weight) + ",\"level\":" + json_string(weight_word(row.weight)) +
           ",\"need\":" + (row.need ? "true" : "false") + ",\"from\":" + json_string(row.from) + ",\"cells\":{";
    for (size_t p = 0; p < row.cells.size(); p += 1) {
      const SupportCell& c = row.cells[p];
      out += std::string(p > 0 ? "," : "") + json_string(grid.pipelines[p].id) + ":{\"outcome\":" + json_string(c.outcome) + ",\"weight\":" + std::to_string(c.weight);
      if (!c.file.empty()) out += ",\"file\":" + json_string(base_name(c.file)) + ",\"line\":" + std::to_string(c.line);
      if (!c.section.empty()) out += ",\"section\":" + json_string(c.section);
      if (!c.code.empty()) out += ",\"code\":" + json_string(c.code);
      out += ",\"why\":" + json_string(c.why) + "}";
    }
    out += "}}";
  }
  out += "],\n\"failed\":[";
  bool first = true;
  for (const SupportRow& row : grid.rows) {
    for (size_t p = 0; p < row.cells.size(); p += 1) {
      if (row.cells[p].outcome != "failed") continue;
      out += std::string(first ? "" : ",") + "{\"path\":" + json_string(row.path) + ",\"pipeline\":" + json_string(grid.pipelines[p].id) + ",\"code\":" + json_string(row.cells[p].code) +
             ",\"why\":" + json_string(row.cells[p].why) + "}";
      first = false;
    }
  }
  return out + "]}\n";
}

int run_support(const Args& a) {
  if (!a.bad.empty() || a.plain.size() != 1) return usage("support takes one entry .mol, and an optional --target T and --json", a.json);
  bool from_project = false;
  std::vector<const TargetProfile*> pipes = enabled_pipelines(a.plain, a.target, from_project);
  if (!a.target.empty() && pipes.empty()) return tool_error(Code::MOL0504, "<command line>", "`" + a.target + "` isn't a target", a.json);
  SupportGrid grid = support_grid(a.plain, pipes, true);
  if (!grid.errors.empty()) return report(grid.errors, a.json, "error", false);
  if (!grid.loaded) {
    Project project;
    Diagnostics diags;
    load_project(a.plain, project, diags);
    return report(all_errors(project, diags), a.json, "error", false);
  }
  if (a.json) {
    std::fputs(support_json(grid).c_str(), stdout);
  } else {
    std::printf("%-40s %-12s", "piece", "level");
    for (const SupportPipeline& p : grid.pipelines) std::printf(" %-10s", p.id.c_str());
    std::printf("\n");
    for (const SupportRow& row : grid.rows) {
      std::string level = weight_label(row.weight) + (row.need ? " need" : "");
      std::printf("%-40s %-12s", row.path.substr(0, 40).c_str(), level.c_str());
      for (const SupportCell& c : row.cells) std::printf(" %-10s", c.outcome.c_str());
      std::printf("\n");
    }
    for (const SupportRow& row : grid.rows) {
      for (size_t p = 0; p < row.cells.size(); p += 1) {
        if (row.cells[p].outcome == "failed") std::printf("failed: %s on %s: %s\n", row.path.c_str(), grid.pipelines[p].id.c_str(), row.cells[p].why.c_str());
      }
    }
  }
  bool failed = std::any_of(grid.rows.begin(), grid.rows.end(), [](const SupportRow& r) { return std::any_of(r.cells.begin(), r.cells.end(), [](const SupportCell& c) { return c.outcome == "failed"; }); });
  return failed ? 1 : 0;
}

}  // namespace molten
