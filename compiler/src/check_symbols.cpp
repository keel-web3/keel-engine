// Collecting declarations, resolving types, and looking names up.
#include <cctype>

#include "check.hpp"
#include "checker.hpp"
#include "weights.hpp"
#include "format.hpp"
#include "level.hpp"
#include "from.hpp"
#include "behaviours.hpp"
#include "behaviour_tools.hpp"
#include "triggers.hpp"
#include "cameras.hpp"
#include "ui_layer.hpp"

namespace molten {

namespace {

bool in_list(const std::string& s, std::initializer_list<const char*> list) {
  for (const char* item : list) {
    if (s == item) return true;
  }
  return false;
}

}  // namespace

void check_project(Project& project, Diagnostics& diags) {
  Checker(project, diags).run();
  check_behaviour_lowering(project, diags);
}

void Checker::run() {
  lower_from(p_, d_);
  prepare_behaviours(p_, d_);
  lower_triggers(p_, d_);
  collect();
  for (auto& m : p_.modules) check_module(*m);
  const_cycles();
  check_weights(p_, d_);
  check_behaviours(p_, d_);
  check_game_level(p_, d_);
  check_ui_kit(p_, d_);
  check_cameras(p_, d_);
  behaviour_source_diagnostics(p_, d_);
}

void Checker::declare(NameTable& table, Decl& d) {
  std::vector<Decl*>& same = table[d.name];
  for (Decl* other : same) {
    if (decl_home_[other] == decl_home_[&d]) {
      d_.add(Code::MOL0202, d.span, "`" + d.name + "` is already declared in this module");
      return;
    }
  }
  same.push_back(&d);
}

bool Checker::uses_module(Module& from, Module& home) const {
  for (DeclP& line : from.decls) {
    if (line->kind == DK::Use && line->name == home.name) return true;
  }
  return false;
}

// Names are per module. A file sees its own, then those of the modules it uses. Two used modules with the
// same name are refused where it's read, because a name means one thing. A name only in a module this file
// doesn't use comes back too, so that reach() can say which `use` is missing.
Decl* Checker::named(const NameTable& table, const std::string& name, const Span& at) {
  auto it = table.find(name);
  if (it == table.end()) return nullptr;
  auto here = file_module_.find(at.file);
  if (here == file_module_.end()) return it->second[0];
  Decl* used = nullptr;
  for (Decl* d : it->second) {
    Module* home = decl_home_[d];
    if (home == here->second) return d;
    if (!uses_module(*here->second, *home)) continue;
    if (used != nullptr) {
      d_.add(Code::MOL0211, at, "`" + name + "` is in both " + decl_home_[used]->name + " and " + home->name);
      return used;
    }
    used = d;
  }
  if (used != nullptr) return used;
  reach(*it->second[0], at);
  return it->second[0];
}

// The lowerings fill a face's key column from the kind in the face's module that joins it, and `get` and `row.key`
// read that column, so check asks the same kind.
Decl* Checker::face_key(Decl& face) {
  Module* home = decl_home_[&face];
  for (auto& [name, same] : kinds_) {
    for (Decl* kind : same) {
      if (decl_home_[kind] != home) continue;
      bool joins = false;
      for (DeclP& m : kind->members) joins = joins || (m->kind == DK::Join && m->name == face.name);
      if (!joins) continue;
      for (DeclP& m : kind->members) {
        if (m->kind == DK::Key) return m.get();
      }
    }
  }
  return nullptr;
}

// Joins publish in the owning module. A behaviour may read an imported owner's existing snapshot.
bool Checker::face_here(Decl& face, const Span& at, bool read_only) {
  auto here = file_module_.find(at.file);
  Module* owner = here == file_module_.end() ? nullptr : here->second;
  // An inherited join still belongs to the actual kind, not the source span it was cloned from.
  if (!read_only && c_.owner != nullptr) owner = decl_home_[c_.owner];
  if (owner == nullptr || decl_home_[&face] == owner) return true;
  if (read_only && c_.owner != nullptr && c_.owner->behaviour) return true;
  d_.add(Code::MOL0432, at, "face `" + face.name + "` is in " + decl_home_[&face]->name + ": a face is joined and read in its own module");
  return false;
}

Decl* Checker::any_named(const NameTable& table, const std::string& name) const {
  auto it = table.find(name);
  return it == table.end() ? nullptr : it->second[0];
}

void Checker::collect_module(Module& m) {
  file_module_[m.file] = &m;
  for (DeclP& dp : m.decls) {
    Decl& d = *dp;
    decl_home_[&d] = &m;
    switch (d.kind) {
      case DK::TypeStruct:
      case DK::TypeEnum:
        if (t_.builtin(d.name) != nullptr) d_.add(Code::MOL0202, d.span, "`" + d.name + "` is a built-in type");
        declare(types_, d);
        break;
      case DK::Event: declare(events_, d); break;
      case DK::Face: declare(faces_, d); break;
      case DK::Kind: declare(kinds_, d); break;
      case DK::State: declare(states_, d); break;
      case DK::Screen: declare(screens_, d); break;
      case DK::Recipe: declare(recipes_, d); break;
      case DK::Space: declare(spaces_, d); break;
      case DK::StubModule: stub_modules_.insert(d.name); break;
      case DK::Fn:
      case DK::Const:
        if (d.stub) {
          auto [stub, fresh] = (d.kind == DK::Fn ? stub_fns_ : stub_consts_).emplace(d.name, &d);
          if (!fresh) d_.add(Code::MOL0202, d.span, "`" + d.name + "` is already declared");
          size_t dot = d.name.find('.');
          if (dot != std::string::npos) stub_namespaces_.insert(d.name.substr(0, dot));
        } else {
          auto [it, added] = module_names_.emplace(m.short_name + "." + d.name, &d);
          if (!added) d_.add(Code::MOL0202, d.span, "`" + d.name + "` is already declared in this module");
        }
        break;
      default:
        break;
    }
    if (d.stub && m.name != "stubs") d_.add(Code::MOL0209, d.span, "`stub` belongs in the module named stubs");
  }
}

void Checker::collect() {
  for (auto& m : p_.modules) {
    auto [it, added] = modules_.emplace(m->short_name, m.get());
    if (!added) d_.add(Code::MOL0202, m->decls[0]->span, "module `" + m->short_name + "` is declared twice");
  }
  for (auto& m : p_.modules) collect_module(*m);
}

const Type* Checker::resolve(const TypeRef& ref) {
  const Type* out = nullptr;
  if (ref.elem) {
    const Type* elem = resolve(*ref.elem);
    out = ref.size.empty() ? t_.list(elem) : t_.array(elem, std::stol(ref.size, nullptr, 0));
  } else if (ref.name == "int" || ref.name == "real") {
    if (!ref.low) {
      d_.add(Code::MOL0207, ref.span, "`" + ref.name + "` needs its range, as in `" + ref.name + " in 0..100" + (ref.name == "real" ? " step 1/256" : "") + "`: the range is the point");
      return t_.error();
    }
    out = range_type(ref);
    if (out == nullptr) return t_.error();
  } else if (const Type* builtin = t_.builtin(ref.name)) {
    out = builtin;
  } else if (Decl* type = named(types_, ref.name, ref.span)) {
    out = t_.of_decl(type->kind == DK::TypeEnum ? TK::Enum : TK::Struct, type);
  } else if (Decl* face = named(faces_, ref.name, ref.span)) {
    out = t_.of_decl(TK::Row, face);
  } else {
    d_.add(Code::MOL0207, ref.span, "`" + ref.name + "` isn't a type");
    return t_.error();
  }
  return ref.optional ? t_.optional(out) : out;
}

const Type* Checker::param_type(Param& p) {
  if (p.resolved == nullptr && p.type) p.resolved = resolve(*p.type);
  return p.resolved != nullptr ? p.resolved : t_.error();
}

const Type* Checker::decl_type(Decl& d) {
  if (d.vtype == nullptr) d.vtype = resolve(*d.type);
  return d.vtype;
}

void Checker::banned_decl(const std::string& name, const Span& span) {
  if (name == "entropy") {
    d_.add(Code::MOL0406, span, "`entropy` is the one source of real randomness, so nothing else takes its name");
    return;
  }
  banned_use(name, span, false);
}

std::string Checker::place_name() const {
  const DK owner = c_.owner != nullptr ? c_.owner->kind : DK::Module;
  switch (c_.where) {
    case Where::Fn:
      if (owner == DK::Recipe) return "a recipe";
      if (owner == DK::Space) return "a space";
      if (c_.piece != nullptr && c_.piece->kind == DK::Const) return "a const";
      return "a fn, which is pure";
    case Where::Always: return "an always line";
    case Where::Action: return "an action";
    default: break;
  }
  if (owner == DK::Screen) return "a screen";
  if (owner == DK::Recipe) return "a recipe";
  if (owner == DK::Space) return "a space";
  return "a let or a starting value";
}

bool Checker::live_read(bool clock, const Span& span) {
  const Determinism& det = p_.determinism;
  const std::string word = clock ? "`now`" : "`entropy()`";
  const Code banned = clock ? Code::MOL0405 : Code::MOL0406;
  const std::string what = clock ? " reads the wall clock" : " isn't seeded";
  if (det.value) {
    d_.add(banned, span, word + what + ", and this game is deterministic: " + det.why);
    return true;
  }
  if (!c_.live) {
    d_.add(Code::MOL0430, span, word + " is read only in a rule or an on, and this is " + place_name() + ": pass the value in");
    return true;
  }
  if (clock ? !det.clock : !det.entropy) {
    d_.add(Code::MOL0523, span, word + (clock ? " needs a wall clock" : " needs real randomness") + ", and " + det.label + " (" + det.machine +
                                    ") has none Molten can read: its profile says " + (clock ? "clock" : "entropy") + ": false");
    return true;
  }
  p_.live_reads.push_back(span);
  return false;
}

bool Checker::banned_use(const std::string& name, const Span& span, bool field) {
  if (field) {
    if (name == "now") { d_.add(Code::MOL0405, span, "`now` is a wall clock"); return true; }
    if (name == "random" || name == "rand") { d_.add(Code::MOL0406, span, "`" + name + "` isn't seeded"); return true; }
    if (name == "update") { d_.add(Code::MOL0407, span, "there's no update"); return true; }
    return false;
  }
  if (in_list(name, {"Date", "now", "clock", "performance", "setTimeout", "setInterval", "requestAnimationFrame"})) {
    d_.add(Code::MOL0405, span, "`" + name + "` reads a wall clock");
    return true;
  }
  if (in_list(name, {"random", "rand", "Math"})) {
    d_.add(Code::MOL0406, span, "`" + name + "` isn't seeded");
    return true;
  }
  if (in_list(name, {"update", "Update", "onUpdate", "on_update", "deltaTime", "delta_time", "dt"})) {
    d_.add(Code::MOL0407, span, "`" + name + "` isn't how time works here");
    return true;
  }
  return false;
}

void Checker::pool_or_lod(const std::string& name, const Span& span) {
  std::string low;
  for (char ch : name) low += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  auto has_word = [&](const std::string& word) {
    return low == word || low.rfind(word + "_", 0) == 0 || (low.size() > word.size() && low.compare(low.size() - word.size() - 1, word.size() + 1, "_" + word) == 0);
  };
  if (has_word("pool") || has_word("lod")) d_.add(Code::MOL0409, span, "`" + name + "` looks like a hand-written pool or LOD");
}

Decl* Checker::find_in(Decl* block, const std::string& name) const {
  if (block == nullptr) return nullptr;
  for (DeclP& m : block->members) {
    switch (m->kind) {
      case DK::Key: case DK::In: case DK::Art: case DK::Var: case DK::Let: case DK::Action:
        if (m->name == name) return m.get();
        break;
      default:
        break;
    }
  }
  return nullptr;
}

Decl* Checker::find_member(const std::string& name) const {
  if (Decl* m = find_in(c_.cut, name)) return m;
  return find_in(c_.owner, name);
}

Ctx Checker::ctx_for(Decl* owner, Decl* cut, Module* module) {
  Ctx c;
  c.owner = owner;
  c.cut = cut;
  c.module = module;
  c.sim = owner == nullptr || owner->kind != DK::Screen;
  if (owner != nullptr && owner->kind == DK::Screen && owner->cond) facts_of(*owner->cond, true, c.facts);
  if (owner != nullptr) {
    for (Param& p : owner->params) c.locals.push_back({p.name, param_type(p), true, false, {}});
  }
  return c;
}

const Type* Checker::infer(Decl& m) {
  if (m.visit == 2) return m.vtype;
  if (m.visit == 1) {
    d_.add(Code::MOL0309, m.span, "`" + m.name + "` depends on itself");
    return t_.error();
  }
  m.visit = 1;
  Ctx saved = std::move(c_);
  c_ = ctx_for(m.owner, m.cut, saved.module);
  const Type* type = settled(*m.value);
  c_ = std::move(saved);
  m.vtype = type;
  m.visit = 2;
  return type;
}

const Type* Checker::member_type(Decl& m) {
  switch (m.kind) {
    case DK::Key:
    case DK::In:
    case DK::Var:
      return decl_type(m);
    case DK::Art:
    case DK::Let:
      return infer(m);
    default:
      return t_.void_type();
  }
}

Decl* Checker::stub_fn(const std::string& name, const Span& at) {
  auto it = stub_fns_.find(name);
  if (it == stub_fns_.end()) return nullptr;
  reach(*it->second, at);
  return it->second;
}

// A name in another module is reachable only through a `use` in the file that names it.
void Checker::reach(Decl& d, const Span& at) {
  auto home = decl_home_.find(&d);
  auto here = file_module_.find(at.file);
  if (home == decl_home_.end() || here == file_module_.end() || home->second == here->second) return;
  for (DeclP& line : here->second->decls) {
    if (line->kind == DK::Use && line->name == home->second->name) return;
  }
  d_.add(Code::MOL0210, at, "`" + d.name + "` is in " + home->second->name + ", and this file has no `use " + home->second->name + "`");
}

Module* Checker::used_module(const std::string& short_name) {
  if (c_.module == nullptr) return nullptr;
  for (DeclP& d : c_.module->decls) {
    if (d->kind != DK::Use) continue;
    size_t dot = d->name.rfind('.');
    std::string last = dot == std::string::npos ? d->name : d->name.substr(dot + 1);
    if (last == short_name) {
      auto it = modules_.find(short_name);
      return it == modules_.end() ? nullptr : it->second;
    }
  }
  return nullptr;
}

bool Checker::known_namespace(const std::string& name) const {
  return stub_namespaces_.count(name) != 0 || modules_.count(name) != 0;
}

void Checker::note_read(Decl* d) {
  if (c_.piece != nullptr && d != nullptr) c_.piece->reads.push_back(d);
}

void Checker::const_cycles() {
  // Walks const -> const and const -> fn -> const. A cycle through a const can't be initialised.
  for (auto& [name, start] : module_names_) {
    if (start->kind != DK::Const) continue;
    std::vector<Decl*> stack = {start};
    std::set<Decl*> seen;
    bool cycle = false;
    while (!stack.empty() && !cycle) {
      Decl* d = stack.back();
      stack.pop_back();
      for (Decl* read : d->reads) {
        if (read == start) cycle = true;
        if (seen.insert(read).second) stack.push_back(read);
      }
    }
    if (cycle) d_.add(Code::MOL0309, start->span, "`" + start->name + "` depends on itself");
  }
}

}  // namespace molten
