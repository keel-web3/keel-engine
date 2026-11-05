// Declarations and their members.
#include <functional>
#include <limits>
#include <set>

#include <algorithm>

#include "checker.hpp"
#include "weights.hpp"
#include "target.hpp"
#include "target_groups.hpp"
#include "format.hpp"
#include "targets.hpp"
#include "ui_kit.hpp"
#include "ui_layer.hpp"

namespace molten {

namespace {

bool known_target(const std::string& name) {
  static const char* const names[] = {"desktop", "phone", "n64", "gbc", "browser", "web", "chain", "steam", "apple", "android", "switch", "server", "ps1", "saturn", "ds", "psp", "ps2", "gamecube", "wii", "3ds", "new3ds", "dreamcast", "xbox", "ps3", "xbox360", "wiiu"};
  for (const char* n : names) {
    if (name == n) return true;
  }
  return false;
}

// A `target` section: a target above, a class by its section name (`target early3d`), or a tiles machine of its own.
bool known_section(const std::string& name) {
  static const char* const machines[] = {"gb", "gg", "nes", "sms", "gba", "md", "snes"};
  for (const char* n : machines) {
    if (name == n) return true;
  }
  return known_target(name) || !class_of_section(name).empty() || is_group(name) || name == "where";
}

}  // namespace

void Checker::check_module(Module& m) {
  c_ = Ctx();
  c_.module = &m;
  for (DeclP& d : m.decls) {
    if (d->kind == DK::Use && modules_.count(d->name.substr(d->name.rfind('.') + 1)) == 0 && stub_modules_.count(d->name) == 0) {
      d_.add(Code::MOL0203, d->span, "`" + d->name + "` isn't a module here");
    }
    if (d->kind == DK::Use) {
      auto it = modules_.find(d->name.substr(d->name.rfind('.') + 1));
      if (it != modules_.end() && it->second->name != d->name && stub_modules_.count(d->name) == 0) {
        d_.add(Code::MOL0203, d->span, "`" + d->name + "` isn't a module here");
      }
    }
  }
  for (DeclP& d : m.decls) {
    c_ = Ctx();
    c_.module = &m;
    check_top(*d);
  }
}

void Checker::check_top(Decl& d) {
  switch (d.kind) {
    case DK::Const: check_const(d); break;
    case DK::Fn: check_fn(d); break;
    case DK::Recipe: check_recipe(d); break;
    case DK::Entry: check_entry(d); break;
    case DK::Kind: check_kind(d); break;
    case DK::State: check_state(d); break;
    case DK::Screen: check_screen(d); break;
    case DK::Theme: check_theme(d); break;
    case DK::Space: check_space(d); break;
    case DK::Target: check_target(d); break;
    case DK::TypeStruct:
    case DK::Face:
      {
        std::set<std::string> seen;
        for (DeclP& f : d.members) {
          if (!seen.insert(f->name).second) d_.add(Code::MOL0202, f->span, "`" + f->name + "` is already a field");
          decl_type(*f);
        }
      }
      break;
    case DK::TypeEnum:
      {
        std::set<std::string> seen;
        for (const std::string& n : d.names) {
          if (!seen.insert(n).second) d_.add(Code::MOL0202, d.span, "`" + n + "` is listed twice");
        }
      }
      break;
    case DK::Event:
      {
        std::set<std::string> seen;
        for (Param& p : d.params) {
          if (!seen.insert(p.name).second) d_.add(Code::MOL0202, p.span, "`" + p.name + "` is already a field");
          param_type(p);
        }
      }
      break;
    case DK::Always:
      c_.where = Where::Always;
      condition(*d.value);
      break;
    case DK::Vector: {
      Expr& v = *d.value;
      bool found = v.kind == EK::Name && c_.module != nullptr && module_names_.count(c_.module->short_name + "." + v.text) != 0;
      // `name.level` is one level of a recipe.
      if (v.kind == EK::Field && v.kids[0]->kind == EK::Name) {
        if (Decl* recipe = named(recipes_, v.kids[0]->text, v.span)) {
          for (DeclP& m : recipe->members) found = found || (m->kind == DK::Level && m->name == v.text);
        }
      }
      if (!found) d_.add(Code::MOL0201, v.span, "a vector names a fn or const in this module, or a recipe's level");
      break;
    }
    default:
      break;
  }
}

void Checker::check_const(Decl& d) {
  if (d.stub) {
    decl_type(d);
    return;
  }
  banned_decl(d.name, d.span);
  c_.piece = &d;
  c_.where = Where::Fn;  // A const is pure, like a fn.
  expect(*d.value, decl_type(d));
  c_.piece = nullptr;
}

void Checker::check_fn(Decl& d) {
  std::set<std::string> seen;
  banned_decl(d.name, d.span);
  pool_or_lod(d.name, d.span);
  push_scope();
  for (Param& p : d.params) {
    const Type* type = param_type(p);
    if (d.stub) continue;
    if (p.is_mut) d_.add(Code::MOL0419, p.span, "a fn is pure, so `" + p.name + "` can't be `mut`. Only a stub can change its argument");
    if (!seen.insert(p.name).second) {
      d_.add(Code::MOL0202, p.span, "`" + p.name + "` is already a parameter");
      continue;
    }
    declare_local(p.name, type, true, p.span);
  }
  const Type* ret = resolve(*d.ret);
  d.vtype = ret;
  if (!d.stub) {
    c_.where = Where::Fn;
    c_.piece = &d;
    block(d.body);
    if (ret->kind != TK::Void && !returns_always(d.body)) d_.add(Code::MOL0308, d.span, "`" + d.name + "` can reach its end without returning");
    if (d.shader) check_shader(d);
    c_.piece = nullptr;
  }
  pop_scope();
}

// Reserved for future use in desktop GLSL 4.60 and GLSL ES 3.00, plus what is a keyword there and a fine name in Molten. A driver may take or refuse each.
bool glsl_reserved(const std::string& name) {
  static const std::set<std::string> words = {
      "active", "asm", "attribute", "buffer", "cast", "centroid", "class", "coherent", "common", "const", "default", "discard", "do", "double", "dvec2", "dvec3", "dvec4", "enum", "extern", "external", "filter",
      "fixed", "flat", "float", "for", "fvec2", "fvec3", "fvec4", "goto", "half", "highp", "hvec2", "hvec3", "hvec4", "image1D", "image2D", "image3D", "in", "inline", "inout", "input", "int", "interface", "invariant",
      "layout", "long", "lowp", "mat2", "mat3", "mat4", "mediump", "namespace", "noinline", "noperspective", "out", "output", "packed", "partition", "patch", "precise", "precision", "public", "readonly", "resource",
      "restrict", "return", "row_major", "sample", "sampler1D", "sampler2D", "sampler3D", "samplerCube", "shared", "short", "sizeof", "smooth", "static", "struct", "subroutine", "superp", "switch", "template", "this",
      "typedef", "uint", "uniform", "union", "unsigned", "using", "varying", "vec2", "vec3", "vec4", "void", "volatile", "while", "writeonly"};
  return words.count(name) != 0 || name.rfind("gl_", 0) == 0;
}

// The render levels: exact maths at every level, and whole numbers at the top two. Names a driver might refuse go too.
void Checker::check_shader(Decl& d) {
  if (glsl_reserved(d.name)) d_.add(Code::MOL0518, d.span, "`" + d.name + "` is reserved in desktop GLSL");
  for (const Param& p : d.params) {
    if (glsl_reserved(p.name)) d_.add(Code::MOL0518, p.span, "`" + p.name + "` is reserved in desktop GLSL");
  }
  if (d.level < 1 || d.level > 3) d_.add(Code::MOL0511, d.span, "`" + d.name + "` says level " + std::to_string(d.level) + ", and the levels are 1, 2 and 3");
  bool integers = d.level >= 2 && d.level <= 3;
  auto real = [](const Type* t) { return t != nullptr && is_float(t); };
  std::function<void(Expr*)> expr = [&](Expr* e) {
    if (e == nullptr) return;
    if (integers && real(e->type)) {
      d_.add(Code::MOL0511, e->span, "level " + std::to_string(d.level) + " is integers all the way, and this is a real number");
      integers = false;
    }
    for (ExprP& k : e->kids) expr(k.get());
  };
  std::function<void(Block&)> walk = [&](Block& b) {
    for (StmtP& s : b.stmts) {
      if (s->kind == SK::Let && glsl_reserved(s->name)) d_.add(Code::MOL0518, s->span, "`" + s->name + "` is reserved in desktop GLSL");
      expr(s->a.get());
      expr(s->b.get());
      walk(s->then_block);
      walk(s->else_block);
    }
  };
  walk(d.body);
}

void Checker::unique_members(Decl& d) {
  std::set<std::string> seen;
  for (DeclP& m : d.members) {
    if (m->aside) continue;
    switch (m->kind) {
      case DK::Key: case DK::In: case DK::Art: case DK::Var: case DK::Let: case DK::Rule: case DK::On: case DK::Action: case DK::Home: case DK::Item: case DK::Level:
        if (!seen.insert(m->name).second) d_.add(Code::MOL0202, m->span, "`" + m->name + "` is already in " + d.name);
        break;
      default:
        break;
    }
  }
}

void Checker::check_tier(Decl& d) {
  auto known = [](const std::string& tier) { return tier == "core" || tier == "feature" || tier == "detail"; };
  if (!d.tier.empty() && !known(d.tier)) d_.add(Code::MOL0502, d.tier_span, "`" + d.tier + "` isn't a tier");
  int level = d.weight >= 0 ? d.weight : d.group != 0 && d.group_weight >= 0 ? d.group_weight : tier_weight(d.tier);
  if (d.else_value && (level < 1 || level > 3)) {
    d_.add(Code::MOL0503, d.else_value->span, level < 0 ? "only a faithful, close or loose line takes an else: write the word before it, such as `faithful draw ...`"
                                                          : "only a faithful, close or loose line takes an else, and this one is " + weight_label(level));
  }
}

void Checker::check_levels(Decl& d) {
  Decl* first = nullptr;
  for (DeclP& m : d.members) {
    if (m->kind == DK::Level && first == nullptr) first = m.get();
  }
  if (first == nullptr || first->name != "full") {
    d_.add(Code::MOL0506, first != nullptr ? first->span : d.span, d.name + " needs `level full` first");
  }
}

void Checker::check_recipe(Decl& d) {
  no_mut(d);
  banned_decl(d.name, d.span);
  unique_members(d);
  c_ = ctx_for(&d, nullptr, c_.module);
  c_.where = Where::Fn;  // A recipe is a pure function of its key.
  bool identity = false;
  for (DeclP& m : d.members) {
    m->owner = &d;
    if (m->kind == DK::Identity) {
      identity = true;
      if (m->visit == 0) {
        m->vtype = settled(*m->value);
        m->visit = 2;
      }
      declare_local("identity", m->vtype, false, m->span);
    }
  }
  if (!identity) d_.add(Code::MOL0507, d.span, d.name + " has no identity");
  for (Param& p : d.params) {
    const Type* type = param_type(p);
    if (p.low) expect(*p.low, type);
    if (p.high) expect(*p.high, type);
    if (p.fallback) expect(*p.fallback, type);
  }
  check_parts(d);
  check_levels(d);
  for (DeclP& m : d.members) {
    if (m->kind == DK::Level) settled(*m->value);
  }
}

void Checker::check_space(Decl& d) {
  no_mut(d);
  banned_decl(d.name, d.span);
  unique_members(d);
  c_ = ctx_for(&d, nullptr, c_.module);
  c_.where = Where::Fn;  // A space is what follows from its key.
  bool has_cells = false;
  bool has_keep = false;
  for (DeclP& m : d.members) {
    m->owner = &d;
    if (m->kind == DK::Cells) {
      has_cells = true;
      settled(*m->value);
    } else if (m->kind == DK::Keep) {
      has_keep = true;
      std::set<std::string> seen;
      for (KeepLimit& limit : m->keeps) {
        if (!known_target(limit.target)) d_.add(Code::MOL0504, limit.span, "`" + limit.target + "` isn't a target");
        if (!seen.insert(limit.target).second) d_.add(Code::MOL0202, limit.span, "`" + limit.target + "` is listed twice");
      }
      for (const char* needed : {"desktop", "phone", "n64", "gbc"}) {
        if (seen.count(needed) == 0) d_.add(Code::MOL0505, m->span, std::string("keep has no limit for ") + needed);
      }
    } else if (m->kind == DK::Item) {
      push_scope();
      Decl* cell = any_named(types_, "Cell");
      for (Param& p : m->params) {
        p.resolved = p.type ? param_type(p) : (cell != nullptr ? t_.of_decl(TK::Struct, cell) : t_.any());
        declare_local(p.name, p.resolved, true, p.span);
      }
      settled(*m->value);
      pop_scope();
    } else if (m->kind == DK::Level) {
      settled(*m->value);
    }
  }
  if (!has_cells || !has_keep) d_.add(Code::MOL0509, d.span, d.name + " needs both cells and keep");
  check_levels(d);
}

void Checker::rule_only_copies(Decl& m) {
  if (m.every || m.cond || m.body.stmts.size() != 1) return;
  Stmt& s = *m.body.stmts[0];
  if (s.kind != SK::Assign || s.a->kind != EK::Name) return;
  // Reading itself means the value builds up over ticks, which is real state. So does `now` or `entropy()`: a let can't
  // read either, so the var is the only place a sample of the world can be kept.
  std::vector<const Expr*> stack = {s.b.get()};
  while (!stack.empty()) {
    const Expr* e = stack.back();
    stack.pop_back();
    if (e->kind == EK::Name && e->text == s.a->text) return;
    if (e->kind == EK::Name && e->text == "now") return;
    if (e->kind == EK::Call && e->kids[0]->kind == EK::Name && e->kids[0]->text == "entropy") return;
    for (const ExprP& kid : e->kids) stack.push_back(kid.get());
  }
  d_.add(Code::MOL0404, m.span, "rule `" + m.name + "` only copies into `" + s.a->text + "`");
}

void Checker::check_rule(Decl& m) {
  banned_decl(m.name, m.span);
  pool_or_lod(m.name, m.span);
  size_t mark = c_.facts.size();
  bool was_live = c_.live;
  c_.live = true;
  if (m.every) expect(*m.every, t_.i32());
  if (m.cond) {
    condition(*m.cond);
    facts_of(*m.cond, true, c_.facts);
  }
  Where saved = c_.where;
  c_.where = Where::Rule;
  block(m.body);
  c_.where = saved;
  c_.live = was_live;
  c_.facts.resize(mark);
  rule_only_copies(m);
}

void Checker::no_mut(Decl& d) {
  for (Param& p : d.params) {
    if (p.is_mut) d_.add(Code::MOL0419, p.span, "only a stub fn can take `mut`");
  }
}

void Checker::check_on(Decl& m) {
  no_mut(m);
  Decl* event = named(events_, m.name, m.span);
  if (event == nullptr) {
    d_.add(Code::MOL0208, m.span, "`" + m.name + "` isn't an event");
    return;
  }
  if (m.params.size() != 1) {
    d_.add(Code::MOL0304, m.span, "on takes one name for the event");
    return;
  }
  m.params[0].resolved = t_.of_decl(TK::Struct, event);
  Where saved = c_.where;
  bool was_live = c_.live;
  c_.where = Where::On;
  c_.live = true;
  push_scope();
  declare_local(m.params[0].name, m.params[0].resolved, true, m.params[0].span);
  block(m.body);
  pop_scope();
  c_.where = saved;
  c_.live = was_live;
}

void Checker::check_action(Decl& m) {
  no_mut(m);
  Where saved = c_.where;
  c_.where = Where::Action;
  push_scope();
  for (Param& p : m.params) declare_local(p.name, param_type(p), true, p.span);
  block(m.body);
  pop_scope();
  c_.where = saved;
}

// A part path as written: `hull.aft`, or nothing if this isn't one.
static std::string path_text(const Expr& e) {
  if (e.kind == EK::Name) return e.text;
  if (e.kind != EK::Field) return "";
  std::string base = path_text(*e.kids[0]);
  return base.empty() ? "" : base + "." + e.text;
}

static bool under(const std::string& path, const std::string& prefix) { return path == prefix || path.rfind(prefix + ".", 0) == 0; }

namespace {

const Expr* reads_param(const Expr& e, const Decl& recipe) {
  if (e.kind == EK::Name) {
    for (const Param& p : recipe.params) {
      if (p.name == e.text) return &e;
    }
  }
  for (const ExprP& k : e.kids) {
    if (const Expr* found = k ? reads_param(*k, recipe) : nullptr) return found;
  }
  return nullptr;
}

}  // namespace

void Checker::check_parts(Decl& d) {
  std::set<std::string> paths;
  for (DeclP& m : d.members) {
    if (m->kind == DK::Part && !paths.insert(m->name).second) d_.add(Code::MOL0421, m->span, "`" + m->name + "` is already a part of " + d.name);
  }
  for (DeclP& m : d.members) {
    if (m->kind != DK::Part) continue;
    m->owner = &d;
    push_scope();
    if (m->key) {
      const Type* list = settled(*m->key);
      if (list->kind != TK::List && list->kind != TK::Error) d_.add(Code::MOL0301, m->key->span, "`each` needs a list, and this is " + list->name);
      if (list->kind == TK::List) declare_local("it", list->elem, false, m->key->span);
    }
    if (m->value) {
      if (const Expr* key = reads_param(*m->value, d)) d_.add(Code::MOL0427, key->span, "`" + key->text + "` is a key of " + d.name + ", and part `" + m->name + "` is made from identity alone");
      const Type* art = settled(*m->value);
      if (art->kind != TK::Error && (art->kind != TK::List || art->elem->name != "f32")) d_.add(Code::MOL0422, m->value->span, "`" + m->name + "` is " + art->name + ", and a part's art is [f32]");
    }
    for (FieldInit& f : m->fields) {
      if (!f.value) continue;
      const Type* value = settled(*f.value);
      if (value->kind != TK::Error && !is_numeric(value) && value->kind != TK::Enum && value->kind != TK::Bool && value->kind != TK::Text) d_.add(Code::MOL0423, f.value->span, "`" + f.name + "` is " + value->name);
    }
    if (m->target) {
      std::string path = path_text(*m->target);
      bool named = !path.empty() && paths.count(path) != 0;
      if (!named) {
        bool local = false;
        const Expr* root = m->target.get();
        while (root->kind == EK::Field) root = root->kids[0].get();
        local = root->kind == EK::Name && root->text == "it" && m->key;
        if (!local) {
          d_.add(Code::MOL0420, m->target->span, "`" + format_expr(*m->target) + "` isn't a part of " + d.name);
        } else {
          const Type* number = settled(*m->target);
          if (number->kind != TK::Error && !is_int(number)) d_.add(Code::MOL0420, m->target->span, "`on` takes a part's path or its number, and this is " + number->name);
        }
      }
    }
    pop_scope();
  }
}

Decl* Checker::recipe_of_art(Decl& art) {
  if (art.kind != DK::Art || !art.value || art.value->kind != EK::Call || art.value->kids[0]->kind != EK::Name) return nullptr;
  Decl* recipe = named(recipes_, art.value->kids[0]->text, art.value->span);
  if (recipe == nullptr) return nullptr;
  for (DeclP& p : recipe->members) {
    if (p->kind == DK::Part) return recipe;
  }
  return nullptr;
}

// A kind joins a recipe through its own `art` line, in this file's module or one it uses. Nothing is joined
// by name, so a recipe and its kind can sit in separate modules.
Decl* Checker::kind_of_recipe(Decl& recipe, Decl& entry) {
  Module* here = decl_home_[&entry];
  Decl* found = nullptr;
  for (auto& [name, same] : kinds_) {
    for (Decl* kind : same) {
      Module* home = decl_home_[kind];
      if (home != here && !uses_module(*here, *home)) continue;
      for (DeclP& m : kind->members) {
        if (m->kind != DK::Art || !m->value || m->value->kind != EK::Call || m->value->kids[0]->kind != EK::Name) continue;
        if (named(recipes_, m->value->kids[0]->text, m->value->span) != &recipe) continue;
        if (found != nullptr && found != kind) {
          d_.add(Code::MOL0429, entry.value->span, "`" + recipe.name + "` is worn by both " + found->name + " and " + kind->name);
          return found;
        }
        found = kind;
      }
    }
  }
  return found;
}

// One line says how this kind keeps lost parts: which art gives the paths, which var holds the wear, and how.
void Checker::check_wear(Decl& m) {
  if (c_.owner == nullptr || c_.owner->kind != DK::Kind) {
    d_.add(Code::MOL0428, m.span, "wear belongs in a kind");
    return;
  }
  for (DeclP& other : c_.owner->members) {
    if (other->kind == DK::Wear && other.get() != &m && other->span.line < m.span.line) {
      d_.add(Code::MOL0428, m.span, c_.owner->name + " already has a wear line, so `lose` means one thing");
      return;
    }
  }
  Decl* art = find_in(c_.owner, m.name);
  if (art == nullptr || recipe_of_art(*art) == nullptr) {
    d_.add(Code::MOL0428, m.span, "`" + m.name + "` isn't an art from a recipe with parts");
    return;
  }
  Decl* var = find_in(c_.owner, m.bind);
  if (var == nullptr || var->kind != DK::Var) {
    d_.add(Code::MOL0428, m.span, "`" + m.bind + "` isn't a var of " + c_.owner->name);
    return;
  }
  push_scope();
  declare_local("part", t_.i32(), true, m.span);
  expect(*m.value, member_type(*var));
  pop_scope();
}

void Checker::check_lose(Stmt& s) {
  if (c_.owner == nullptr || c_.owner->kind != DK::Kind || (c_.where != Where::Rule && c_.where != Where::On)) {
    d_.add(Code::MOL0424, s.span, "lose runs in a rule or on of a kind");
    return;
  }
  Decl* wear = nullptr;
  for (DeclP& m : c_.owner->members) {
    if (m->kind == DK::Wear && wear == nullptr) wear = m.get();
  }
  Decl* art = wear != nullptr ? find_in(c_.owner, wear->name) : nullptr;
  Decl* recipe = art != nullptr ? recipe_of_art(*art) : nullptr;
  if (recipe == nullptr) {
    d_.add(Code::MOL0424, s.span, c_.owner->name + " needs a line such as `wear design: parts = damage.lost(data.damage, parts, part)`");
    return;
  }
  s.wear = wear;
  Expr* path = s.a.get();
  Expr* index = nullptr;
  if (path->kind == EK::Index) {
    index = path->kids[1].get();
    path = path->kids[0].get();
  }
  std::string name = path_text(*path);
  bool found = false;
  for (DeclP& p : recipe->members) {
    if (p->kind == DK::Part && under(p->name, name) && p->name == name) found = true;
  }
  if (!found) d_.add(Code::MOL0420, s.a->span, "`" + format_expr(*s.a) + "` isn't a part of " + recipe->name);
  if (index != nullptr) settled(*index);
  s.name = name;
}

void Checker::check_entry(Decl& d) {
  // Walk down to the call: what's after it is a path.
  std::vector<Expr*> chain;
  Expr* e = d.value.get();
  while (e->kind == EK::Field || e->kind == EK::Index) {
    chain.push_back(e);
    e = e->kids[0].get();
  }
  std::reverse(chain.begin(), chain.end());
  Decl* recipe = nullptr;
  if (e->kind == EK::Call && e->kids[0]->kind == EK::Name) recipe = named(recipes_, e->kids[0]->text, e->span);
  if (recipe == nullptr) {
    d_.add(Code::MOL0425, d.value->span, "`" + format_expr(*d.value) + "` isn't a recipe and a key");
    return;
  }
  d.entry_recipe = recipe;
  d.entry_kind = kind_of_recipe(*recipe, d);
  d.entry_args.assign(recipe->params.size(), nullptr);
  d.entry_each.assign(recipe->params.size(), false);
  for (size_t i = 1; i < e->kids.size(); i += 1) {
    const std::string& name = i - 1 < e->arg_names.size() ? e->arg_names[i - 1] : std::string();
    size_t at = recipe->params.size();
    for (size_t k = 0; k < recipe->params.size(); k += 1) {
      if (name.empty() ? k == i - 1 : recipe->params[k].name == name) at = k;
    }
    if (at == recipe->params.size()) {
      d_.add(Code::MOL0304, e->kids[i]->span, recipe->name + " has no argument `" + name + "`");
      continue;
    }
    const Type* want = param_type(recipe->params[at]);
    if (e->kids[i]->kind == EK::Name && e->kids[i]->text == "each") {
      if (want->kind != TK::Enum) d_.add(Code::MOL0426, e->kids[i]->span, "`" + recipe->params[at].name + "` is " + want->name);
      d.entry_each[at] = true;
      continue;
    }
    expect(*e->kids[i], want);
    d.entry_args[at] = e->kids[i].get();
  }
  size_t step = 0;
  std::string path;
  for (; step < chain.size(); step += 1) {
    Expr* link = chain[step];
    if (link->kind == EK::Index) {
      settled(*link->kids[1]);
      d.entry_index = link->kids[1].get();
      continue;
    }
    const std::string& word = link->text;
    if (word == "art" || word == "rule" || word == "var") {
      d.entry_tail = word;
      break;
    }
    if (word == "anim" || word == "sound") {
      d.entry_tail = word;
      return;
    }
    path = path.empty() ? word : path + "." + word;
  }
  if (d.entry_tail == "rule" || d.entry_tail == "var") {
    if (step + 1 >= chain.size() || chain[step + 1]->kind != EK::Field) {
      d_.add(Code::MOL0420, d.value->span, "`." + d.entry_tail + "` needs a name after it");
      return;
    }
    d.entry_tail_name = chain[step + 1]->text;
    bool part_var = !path.empty() && d.entry_tail == "var" && d.entry_tail_name == "health";
    bool found = part_var;
    if (d.entry_kind != nullptr && !part_var) {
      for (DeclP& m : d.entry_kind->members) {
        if (m->name == d.entry_tail_name && ((d.entry_tail == "rule" && m->kind == DK::Rule) || (d.entry_tail == "var" && m->kind == DK::Var))) found = true;
      }
    }
    if (!found) d_.add(Code::MOL0420, d.value->span, "`" + d.entry_tail_name + "` isn't a " + d.entry_tail + " of " + recipe->name + (d.entry_kind == nullptr ? ": no kind this file uses has an art from it" : ""));
  }
  if (path.empty()) {
    if (d.target) d_.add(Code::MOL0425, d.target->span, "`where` filters a part path or a tag");
    return;
  }
  bool any = false;
  for (DeclP& m : recipe->members) {
    if (m->kind != DK::Part) continue;
    if (under(m->name, path)) any = true;
    if (std::find(m->names.begin(), m->names.end(), path) != m->names.end()) {
      any = true;
      d.entry_tag = true;
    }
  }
  if (!any) d_.add(Code::MOL0420, d.value->span, "`" + path + "` isn't a part or tag of " + recipe->name);
  d.entry_path = {path};
  if (d.target) {
    for (DeclP& m : recipe->members) {
      if (m->kind != DK::Part) continue;
      if (m->key) continue;
    }
    d.entry_path.push_back(d.bind);
    d.entry_path.push_back(format_expr(*d.target));
  }
}

void Checker::check_draw(Decl& m) {
  check_tier(m);
  size_t mark = c_.facts.size();
  if (m.cond) {
    condition(*m.cond);
    facts_of(*m.cond, true, c_.facts);
  }
  if (m.at) expect(*m.at, t_.vec3());
  const char* prefix = m.kind == DK::Draw ? "draw." : "show.";
  auto call_one = [&](Expr& e) {
    if (e.kind != EK::Call || e.kids[0]->kind != EK::Name) {
      d_.add(Code::MOL0110, e.span, "a draw or show is a call, such as `mesh(design)`");
      return;
    }
    const std::string& name = e.kids[0]->text;
    if (m.draw_space) {
      Decl* space = named(spaces_, name, e.span);
      if (space == nullptr) {
        d_.add(Code::MOL0201, e.span, "`" + name + "` isn't a space");
        return;
      }
      e.type = call_decl(e, *space, 0, Ref::Space);
    } else if (Decl* recipe = m.kind == DK::Draw ? named(recipes_, name, e.span) : nullptr) {
      e.type = call_decl(e, *recipe, 0, Ref::Recipe);
    } else if (Decl* stub = stub_fn(prefix + name, e.span)) {
      e.type = call_decl(e, *stub, 0, Ref::Stub);
    } else {
      d_.add(Code::MOL0201, e.span, "`" + std::string(prefix) + name + "` isn't declared");
    }
  };
  call_one(*m.value);
  if (m.else_value) call_one(*m.else_value);
  c_.facts.resize(mark);
}

void Checker::check_join(Decl& m) {
  Decl* face = named(faces_, m.name, m.span);
  if (face == nullptr) {
    d_.add(Code::MOL0201, m.span, "`" + m.name + "` isn't a face");
    return;
  }
  if (!face_here(*face, m.span)) return;
  m.join_face = face;
  std::set<std::string> given;
  for (FieldInit& f : m.fields) {
    Decl* field = nullptr;
    for (DeclP& candidate : face->members) {
      if (candidate->name == f.name) field = candidate.get();
    }
    if (field == nullptr) {
      d_.add(Code::MOL0415, f.span, m.name + " has no field `" + f.name + "`");
      return;
    }
    if (!given.insert(f.name).second) {
      d_.add(Code::MOL0415, f.span, "`" + f.name + "` is given twice");
      return;
    }
    ExprP made;
    if (!f.value) made = shorthand(f);
    Expr& value = f.value ? *f.value : *made;
    const Type* want = decl_type(*field);
    const Type* have = check(value, want);
    default_type(value);
    if (have->kind != TK::Error && value.type != want && !is_flex(have) && !widens_to(value.type, want)) {
      d_.add(Code::MOL0415, f.span, "`" + f.name + "` is " + have->name + ", and the face says " + want->name);
      return;
    }
  }
  for (DeclP& field : face->members) {
    if (given.count(field->name) == 0) {
      d_.add(Code::MOL0415, m.span, "missing field `" + field->name + "`");
      return;
    }
  }
}

void Checker::check_home(Decl& m) {
  Decl* stub = stub_fn("Home." + m.name, m.span);
  if (stub == nullptr) {
    d_.add(Code::MOL0201, m.span, "`Home." + m.name + "` isn't declared");
    return;
  }
  m.home_stub = stub;
  if (m.params.size() + 1 != stub->params.size()) {
    d_.add(Code::MOL0304, m.span, "`Home." + m.name + "` takes " + std::to_string(stub->params.size() - 1) + " parameter(s)");
    return;
  }
  push_scope();
  for (size_t i = 0; i < m.params.size(); i += 1) {
    m.params[i].resolved = param_type(stub->params[i + 1]);
    declare_local(m.params[i].name, m.params[i].resolved, true, m.params[i].span);
  }
  expect(*m.value, resolve(*stub->ret));
  pop_scope();
}

void Checker::check_table(Decl& m) {
  check_tier(m);
  if (m.cut_none) return;
  bool on_state = false;
  for (const auto& [name, list] : states_) {
    for (Decl* state : list) on_state = on_state || find_in(state, m.name) != nullptr;
  }
  if (find_member(m.name) == nullptr && !on_state) d_.add(Code::MOL0201, m.span, "`" + m.name + "` isn't a value on this screen");
  size_t mark = c_.facts.size();
  if (m.cond) {
    condition(*m.cond);
    facts_of(*m.cond, true, c_.facts);
  }
  push_scope();
  bool has_each = false;
  for (DeclP& inner : m.members) {
    if (inner->kind == DK::Each) {
      has_each = true;
      const Type* list = settled(*inner->value);
      const Type* elem = t_.error();
      if (list->kind == TK::List || list->kind == TK::Array) {
        elem = list->elem;
      } else if (list->kind != TK::Error) {
        d_.add(Code::MOL0316, inner->value->span, list->name + " can't be walked");
      }
      declare_local(inner->bind, elem, false, inner->span);
      settled(*inner->key);
    } else {
      check_member(*inner);
    }
  }
  if (!has_each) d_.add(Code::MOL0114, m.span, "a table or list needs an `each` line");
  pop_scope();
  c_.facts.resize(mark);
}

void Checker::check_button(Decl& m) {
  Where saved = c_.where;
  c_.where = Where::Action;
  if (m.target) {
    assign(*m.target, m.value.get(), m.span);
    default_type(*m.value);
  } else if (Expr& v = *m.value; v.kind == EK::Call && v.kids[0]->kind == EK::Field && v.kids[0]->kids[0]->kind == EK::Name && states_.count(v.kids[0]->kids[0]->text) != 0) {
    // `game.buy(1)`: an action of a state, with its arguments in order.
    Decl* action = nullptr;
    for (Decl* state : states_[v.kids[0]->kids[0]->text]) {
      for (DeclP& a : state->members) {
        if (a->kind == DK::Action && a->name == v.kids[0]->text) action = a.get();
      }
    }
    m.ui_action = action;
    if (action == nullptr) {
      d_.add(Code::MOL0201, v.span, "`" + v.kids[0]->text + "` isn't an action of that state");
    } else if (action->params.size() != v.kids.size() - 1) {
      d_.add(Code::MOL0304, v.span, "`" + action->name + "` takes " + std::to_string(action->params.size()) + " arguments");
    }
    for (size_t i = 1; i < v.kids.size(); i += 1) settled(*v.kids[i]);
  } else {
    const Type* type = check(*m.value);
    if (type->kind != TK::Error && type->kind != TK::Void) d_.add(Code::MOL0301, m.value->span, "a button runs an action");
  }
  c_.where = saved;
  if (m.off) condition(*m.off);
}

void Checker::check_member(Decl& m) {
  switch (m.kind) {
    case DK::Key:
    case DK::In:
      banned_decl(m.name, m.span);
      pool_or_lod(m.name, m.span);
      decl_type(m);
      break;
    case DK::Tier:
      check_tier(m);
      break;
    case DK::Var: {
      banned_decl(m.name, m.span);
      pool_or_lod(m.name, m.span);
      const Type* type = decl_type(m);
      expect(*m.value, type);
      break;
    }
    case DK::Let:
    case DK::Art:
      banned_decl(m.name, m.span);
      pool_or_lod(m.name, m.span);
      infer(m);
      break;
    case DK::Always: {
      Where saved = c_.where;
      c_.where = Where::Always;
      condition(*m.value);
      c_.where = saved;
      break;
    }
    case DK::Wear: check_wear(m); break;
    case DK::Join: check_join(m); break;
    case DK::Rule: check_rule(m); break;
    case DK::On:
      if (!m.aside) check_on(m);
      break;
    case DK::Action: check_action(m); break;
    case DK::Draw:
    case DK::Show:
      check_draw(m);
      break;
    case DK::Home: check_home(m); break;
    case DK::SpawnEach: {
      const Type* list = settled(*m.value);
      const Type* elem = t_.error();
      if (list->kind == TK::List || list->kind == TK::Array) {
        elem = list->elem;
      } else if (list->kind != TK::Error) {
        d_.add(Code::MOL0316, m.value->span, list->name + " can't be walked");
      }
      push_scope();
      declare_local("it", elem, false, m.span);
      spawn_fields(m.span, m.name, m.fields);
      pop_scope();
      break;
    }
    case DK::Pause:
      condition(*m.cond);
      break;
    case DK::Title:
    case DK::Note:
    case DK::Alert:
    case DK::Text:
    case DK::Column:
      settled(*m.value);
      break;
    case DK::Tabs: {
      Decl* var = find_member(m.name);
      if (var == nullptr || var->kind != DK::Var) {
        d_.add(Code::MOL0201, m.span, "tabs set a var on this screen");
        break;
      }
      const Type* type = member_type(*var);
      if (type->kind != TK::Enum) {
        d_.add(Code::MOL0301, m.span, "tabs set an enum var, and this is " + type->name);
        break;
      }
      for (Tab& tab : m.tabs) {
        bool found = false;
        for (const std::string& n : type->decl->names) found = found || n == tab.name;
        if (!found) d_.add(Code::MOL0206, m.span, type->name + " has no member `" + tab.name + "`");
      }
      break;
    }
    case DK::Table:
    case DK::List:
      check_table(m);
      break;
    case DK::Button: check_button(m); break;
    case DK::Widget: check_widget(m); break;
    case DK::Style: check_style(m); break;
    case DK::UiOn: {
      static const std::set<std::string> inputs = {"up", "down", "left", "right", "confirm", "back"};
      if (inputs.count(m.name) == 0) d_.add(Code::MOL0201, m.span, "`" + m.name + "` isn't an input: up, down, left, right, confirm or back");
      check_button(m);
      break;
    }
    default:
      break;
  }
}

void Checker::check_kind(Decl& d) {
  banned_decl(d.name, d.span);
  unique_members(d);
  c_ = ctx_for(&d, nullptr, c_.module);
  // No level is `core`, like any other piece (MOL0501 is retired).
  for (DeclP& m : d.members) m->owner = &d;
  for (DeclP& m : d.members) check_member(*m);
  // `keep` sizes a table on a machine that builds a cut: the machine, its class's section, or the shared cut's name.
  // Anywhere else it would be read by nothing, and nothing is ignored silently.
  for (DeclP& m : d.members) {
    if (m->kind != DK::Keep) continue;
    // One line names a machine once. A cut that adds its own line beside the shared one is merged, as before.
    std::set<std::string> kept;
    for (const KeepLimit& limit : m->keeps) {
      const TargetProfile* t = target_list().find(limit.target);
      if (!kept.insert(limit.target).second) d_.add(Code::MOL0202, limit.span, "`" + limit.target + "` is listed twice");
      else if (t != nullptr && !needs_section(*t))
        d_.add(Code::MOL0504, limit.span, "`keep " + limit.target + "` sizes nothing: " + t->label + " grows its tables as it goes, so keep names a machine or class that builds a cut, such as gbc, psp or fixedgpu");
      else if (t == nullptr && class_of_section(limit.target).empty())
        d_.add(Code::MOL0504, limit.span, "`" + limit.target + "` isn't a target: keep names a machine or class that builds a cut, such as gbc, psp or fixedgpu");
    }
  }
}

void Checker::check_state(Decl& d) {
  banned_decl(d.name, d.span);
  unique_members(d);
  c_ = ctx_for(&d, nullptr, c_.module);
  for (DeclP& m : d.members) m->owner = &d;
  for (DeclP& m : d.members) check_member(*m);
}

void Checker::check_screen(Decl& d) {
  banned_decl(d.name, d.span);
  unique_members(d);
  c_ = ctx_for(&d, nullptr, c_.module);
  if (d.cond) condition(*d.cond);
  if (d.at) {
    const Type* at = settled(*d.at);
    if (at->kind != TK::Vec3 && at->kind != TK::Error) d_.add(Code::MOL0301, d.at->span, "a world screen sits at a Vec3, and this is " + at->name);
  }
  if (d.width) {
    const Type* width = settled(*d.width);
    if (!is_numeric(width) && width->kind != TK::Error) d_.add(Code::MOL0301, d.width->span, "a world screen's width is a number of world units");
  }
  if (d.ui_on == "panel" && d.ui_panel.size() <= 2) d_.add(Code::MOL0110, d.span, "a panel has a name: `on panel \"monitor\"`");
  if (!d.size_w.empty() && (std::stol(d.size_w) <= 0 || std::stol(d.size_h) <= 0)) d_.add(Code::MOL0110, d.span, "a screen's size is more than nothing");
  // No level is `core`, like any other piece (MOL0501 is retired).
  for (DeclP& m : d.members) m->owner = &d;
  for (DeclP& m : d.members) check_member(*m);
}

// The UI layer's theme (M17): one per game, each line a known style with a whole-number value.
void Checker::check_theme(Decl& d) {
  if (themes_ += 1; themes_ > 1) d_.add(Code::MOL0202, d.span, "a game has one theme; a screen or widget changes it with `style`");
  std::set<std::string> seen;
  const Decl* kit = nullptr;
  for (DeclP& m : d.members) {
    if (!seen.insert(m->name).second) d_.add(Code::MOL0202, m->span, "`" + m->name + "` is already in the theme");
    if (m->name != "kit" && m->name != "seed" && m->name != "version") {
      check_style(*m);
      continue;
    }
    // M18: the theme's UI kit, made by keel/ui:kit from its family, its seed and the theme's own values.
    Expr* v = m->value.get();
    if (m->name == "kit") {
      kit = m.get();
      if (v->kind != EK::Name || mol_kit::family_of(v->text) < 0) d_.add(Code::MOL1201, m->value->span, "a kit is one of the recipe's families: clean, scifi, fantasy or pixel");
      continue;
    }
    if (v->kind != EK::Int) {
      d_.add(Code::MOL0301, m->value->span, "a kit's " + m->name + " is a whole number written out");
      continue;
    }
    const int64_t n = ui_int(v->text);
    if (m->name == "seed" && (n < 0 || n > 0xffffffffLL)) d_.add(Code::MOL1201, m->value->span, "a kit's seed is 0 to 4294967295");
    if (m->name == "version" && (n < 1 || n > std::numeric_limits<int>::max())) d_.add(Code::MOL1201, m->value->span, "a kit's version is 1 to 2147483647: the recipe's version it was made with");
  }
  for (DeclP& m : d.members) {
    if (kit == nullptr && (m->name == "seed" || m->name == "version")) d_.add(Code::MOL1201, m->span, "`" + m->name + "` goes with a kit: add `kit = clean` (or scifi, fantasy, pixel) to the theme");
  }
}

void Checker::check_style(Decl& m) {
  static const std::set<std::string> keys = {"ink", "dim", "surface", "raised", "accent", "good", "bad", "line", "shade", "gap", "pad", "radius", "border",
                                             "text", "title", "small", "outline", "shadow"};
  if (m.ui_on != "theme" && (m.name == "kit" || m.name == "seed" || m.name == "version")) {
    d_.add(Code::MOL1201, m.span, "`" + m.name + "` is the theme's: a game has one UI kit, said in its `theme`, and a `style` changes only its colours and sizes");
    return;
  }
  if (keys.count(m.name) == 0) {
    d_.add(Code::MOL0201, m.span, "`" + m.name + "` isn't a style: ink, dim, surface, raised, accent, good, bad, line, shade, gap, pad, radius, border, text, title, small, outline or shadow");
    return;
  }
  Expr* v = m.value.get();
  if (v->kind == EK::Unary && v->text == "-") v = v->kids[0].get();
  if (v->kind != EK::Int) d_.add(Code::MOL0301, m.value->span, "a style is a whole number written out: a colour as 0xRRGGBB or 0xAARRGGBB, a size in layer units");
}

// A widget of the UI layer, in a screen. What it reads is checked as a screen's lines are; a button-like slot as a button.
void Checker::check_widget(Decl& m) {
  if (m.name == "slot") {
    check_button(m);
    return;
  }
  if (m.cond) condition(*m.cond);
  if (m.name == "bar") {
    for (Expr* e : {m.value.get(), m.target.get()}) {
      const Type* t = settled(*e);
      if (!is_numeric(t) && t->kind != TK::Error) d_.add(Code::MOL0301, e->span, "a bar shows a number");
    }
  } else if (m.name == "chat") {
    const Type* t = settled(*m.value);
    if (t->kind != TK::List && t->kind != TK::Array && t->kind != TK::Error) d_.add(Code::MOL0301, m.value->span, "a chat shows a list of lines");
  } else if (m.value) {
    settled(*m.value);
  }
  for (DeclP& k : m.members) k->owner = m.owner;
  for (DeclP& k : m.members) check_member(*k);
}

void Checker::check_target(Decl& d) {
  if (!known_section(d.name)) {
    d_.add(Code::MOL0504, d.span, "`" + d.name + "` isn't a target, a class or a group (all, 3d, 2d, retro, handheld)");
    return;
  }
  if (d.name == "where") {
    std::string why = filter_problem(d.filter);
    if (!why.empty()) {
      d_.add(Code::MOL0520, d.span, "`where " + d.filter + "`: " + why);
      return;
    }
  }
  const std::string label = d.name == "where" ? "where " + d.filter : d.name;
  for (DeclP& piece : d.members) {
    // A fix and a whole cut mean something only once applied: `check` plays each target through for them.
    if (piece->kind == DK::Fix || piece->whole || (piece->kind != DK::Kind && piece->kind != DK::Screen && piece->kind != DK::State)) continue;
    std::string id = (c_.module != nullptr ? c_.module->name + "." : "") + label + "." + piece->name;
    auto [it, added] = target_cuts_.emplace(id, piece.get());
    if (!added) d_.add(Code::MOL0202, piece->span, "`" + piece->name + "` already has a cut for " + label);
    Decl* base = nullptr;
    if (piece->kind == DK::Kind) base = named(kinds_, piece->name, piece->span);
    if (piece->kind == DK::Screen) base = named(screens_, piece->name, piece->span);
    if (piece->kind == DK::State) base = named(states_, piece->name, piece->span);
    if (base == nullptr) {
      d_.add(Code::MOL0508, piece->span, "there's no such piece to cut: `" + piece->name + "`");
      continue;
    }
    unique_members(*piece);
    c_ = ctx_for(base, piece.get(), c_.module);
    for (DeclP& m : piece->members) {
      m->owner = base;
      m->cut = piece.get();
    }
    for (DeclP& m : piece->members) check_member(*m);
  }
}

}  // namespace molten
