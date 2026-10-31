// Declarations and their members.
#include <set>

#include "checker.hpp"
#include "format.hpp"

namespace molten {

namespace {

bool known_target(const std::string& name) {
  static const char* const names[] = {"desktop", "phone", "n64", "gbc", "browser", "web", "chain", "steam", "apple", "android", "switch", "server"};
  for (const char* n : names) {
    if (name == n) return true;
  }
  return false;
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
    case DK::Kind: check_kind(d); break;
    case DK::State: check_state(d); break;
    case DK::Screen: check_screen(d); break;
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
        auto recipe = recipes_.find(v.kids[0]->text);
        if (recipe != recipes_.end()) {
          for (DeclP& m : recipe->second->members) found = found || (m->kind == DK::Level && m->name == v.text);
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
    c_.piece = nullptr;
  }
  pop_scope();
}

void Checker::unique_members(Decl& d) {
  std::set<std::string> seen;
  for (DeclP& m : d.members) {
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
  if (d.else_value && d.tier != "feature") d_.add(Code::MOL0503, d.else_value->span, "only `tier feature` takes an else");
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
      auto cell = types_.find("Cell");
      for (Param& p : m->params) {
        p.resolved = p.type ? param_type(p) : (cell != types_.end() ? t_.of_decl(TK::Struct, cell->second) : t_.any());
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
  // Reading itself means the value builds up over ticks, which is real state.
  std::vector<const Expr*> stack = {s.b.get()};
  while (!stack.empty()) {
    const Expr* e = stack.back();
    stack.pop_back();
    if (e->kind == EK::Name && e->text == s.a->text) return;
    for (const ExprP& kid : e->kids) stack.push_back(kid.get());
  }
  d_.add(Code::MOL0404, m.span, "rule `" + m.name + "` only copies into `" + s.a->text + "`");
}

void Checker::check_rule(Decl& m) {
  banned_decl(m.name, m.span);
  pool_or_lod(m.name, m.span);
  size_t mark = c_.facts.size();
  if (m.every) expect(*m.every, t_.i32());
  if (m.cond) {
    condition(*m.cond);
    facts_of(*m.cond, true, c_.facts);
  }
  Where saved = c_.where;
  c_.where = Where::Rule;
  block(m.body);
  c_.where = saved;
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
  auto event = events_.find(m.name);
  if (event == events_.end()) {
    d_.add(Code::MOL0208, m.span, "`" + m.name + "` isn't an event");
    return;
  }
  if (m.params.size() != 1) {
    d_.add(Code::MOL0304, m.span, "on takes one name for the event");
    return;
  }
  m.params[0].resolved = t_.of_decl(TK::Struct, event->second);
  Where saved = c_.where;
  c_.where = Where::On;
  push_scope();
  declare_local(m.params[0].name, m.params[0].resolved, true, m.params[0].span);
  block(m.body);
  pop_scope();
  c_.where = saved;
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
      auto it = spaces_.find(name);
      if (it == spaces_.end()) {
        d_.add(Code::MOL0201, e.span, "`" + name + "` isn't a space");
        return;
      }
      reach(*it->second, e.span);
      e.type = call_decl(e, *it->second, 0, Ref::Space);
    } else if (auto it = recipes_.find(name); it != recipes_.end() && m.kind == DK::Draw) {
      reach(*it->second, e.span);
      e.type = call_decl(e, *it->second, 0, Ref::Recipe);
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
  auto face = faces_.find(m.name);
  if (face == faces_.end()) {
    d_.add(Code::MOL0201, m.span, "`" + m.name + "` isn't a face");
    return;
  }
  std::set<std::string> given;
  for (FieldInit& f : m.fields) {
    Decl* field = nullptr;
    for (DeclP& candidate : face->second->members) {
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
  for (DeclP& field : face->second->members) {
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
  if (find_member(m.name) == nullptr) d_.add(Code::MOL0201, m.span, "`" + m.name + "` isn't a value on this screen");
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
    case DK::Join: check_join(m); break;
    case DK::Rule: check_rule(m); break;
    case DK::On: check_on(m); break;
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
    default:
      break;
  }
}

void Checker::check_kind(Decl& d) {
  banned_decl(d.name, d.span);
  unique_members(d);
  c_ = ctx_for(&d, nullptr, c_.module);
  bool has_tier = false;
  for (DeclP& m : d.members) {
    m->owner = &d;
    has_tier = has_tier || m->kind == DK::Tier;
  }
  if (!has_tier) d_.add(Code::MOL0501, d.span, d.name + " has no tier");
  for (DeclP& m : d.members) check_member(*m);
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
  bool has_tier = false;
  for (DeclP& m : d.members) {
    m->owner = &d;
    has_tier = has_tier || m->kind == DK::Tier;
  }
  if (!has_tier) d_.add(Code::MOL0501, d.span, d.name + " has no tier");
  for (DeclP& m : d.members) check_member(*m);
}

void Checker::check_target(Decl& d) {
  if (!known_target(d.name)) {
    d_.add(Code::MOL0504, d.span, "`" + d.name + "` isn't a target");
    return;
  }
  for (DeclP& piece : d.members) {
    std::string id = d.name + "." + piece->name;
    auto [it, added] = target_cuts_.emplace(id, piece.get());
    if (!added) d_.add(Code::MOL0202, piece->span, "`" + piece->name + "` already has a cut for " + d.name);
    Decl* base = nullptr;
    if (piece->kind == DK::Kind && kinds_.count(piece->name) != 0) base = kinds_[piece->name];
    if (piece->kind == DK::Screen && screens_.count(piece->name) != 0) base = screens_[piece->name];
    if (piece->kind == DK::State && states_.count(piece->name) != 0) base = states_[piece->name];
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
