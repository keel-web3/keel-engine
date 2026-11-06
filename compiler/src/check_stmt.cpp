// Statements, and the rules for who can write what.
#include <map>

#include "checker.hpp"
#include "format.hpp"

namespace molten {

void Checker::pop_scope() {
  c_.locals.resize(c_.scopes.back());
  c_.scopes.pop_back();
}

void Checker::declare_local(const std::string& name, const Type* type, bool is_param, const Span& span) {
  banned_decl(name, span);
  size_t base = c_.scopes.empty() ? 0 : c_.scopes.back();
  for (size_t i = 0; i < c_.locals.size(); i += 1) {
    if (c_.locals[i].name != name) continue;
    d_.add(i >= base ? Code::MOL0202 : Code::MOL0205, span, "`" + name + "` is already a name here");
    break;
  }
  if (find_member(name) != nullptr) d_.add(Code::MOL0205, span, "`" + name + "` hides a member");
  if (c_.module != nullptr && module_names_.count(c_.module->short_name + "." + name) != 0) d_.add(Code::MOL0205, span, "`" + name + "` hides a module-level name");
  c_.locals.push_back({name, type, is_param, false, {}});
}

bool Checker::returns_always(const Block& b) const {
  for (const StmtP& s : b.stmts) {
    if (s->kind == SK::Return) return true;
    if (s->kind == SK::If && s->has_else && returns_always(s->then_block) && returns_always(s->else_block)) return true;
  }
  return false;
}

void Checker::block(Block& b) {
  push_scope();
  size_t mark = c_.facts.size();
  for (StmtP& s : b.stmts) statement(*s);
  c_.facts.resize(mark);
  pop_scope();
}

// `value` is null for a `mut` argument: the same write rules, with the new value coming from the call.
void Checker::assign(Expr& target, Expr* value, const Span& span) {
  // Find the root of `a.b[c].d`.
  Expr* root = &target;
  bool direct = true;
  while (root->kind == EK::Field || root->kind == EK::Index || root->kind == EK::Paren) {
    if (root->kind == EK::Index) settled(*root->kids[1]);
    root = root->kids[0].get();
    direct = false;
  }
  bool in_write_place = c_.where == Where::Rule || c_.where == Where::On || c_.where == Where::Action;
  if (c_.where == Where::Fn) {
    d_.add(Code::MOL0402, span, "a fn is pure, so it can't write");
    if (value != nullptr) settled(*value);
    return;
  }
  if (root->kind == EK::Self) {
    d_.add(Code::MOL0110, root->span, "write the field by its name, without self");
    if (value != nullptr) settled(*value);
    return;
  }
  if (root->kind != EK::Name) {
    d_.add(Code::MOL0301, target.span, "this can't be written to");
    if (value != nullptr) settled(*value);
    return;
  }
  const std::string& name = root->text;
  for (const Local& l : c_.locals) {
    if (l.name != name) continue;
    if (l.type->kind == TK::Row || l.type->kind == TK::KindRow) {
      d_.add(Code::MOL0403, target.span, "`" + name + "` is another row: send it an event");
    } else if (l.is_param) {
      d_.add(Code::MOL0410, target.span, "`" + name + "` is a parameter");
    } else {
      d_.add(Code::MOL0401, target.span, "`" + name + "` is a let");
    }
    if (value != nullptr) settled(*value);
    return;
  }
  if (states_.count(name) != 0 && !direct) {
    Decl* state = named(states_, name, target.span);
    bool home = c_.owner == state || (c_.owner != nullptr && c_.owner->kind == DK::Screen && c_.where == Where::Action);
    Expr* first = &target;
    while (first->kids[0].get() != root) first = first->kids[0].get();
    Decl* field = find_in(state, first->text);
    if (first->kind == EK::Field && field != nullptr && field->kind == DK::Let) {
      d_.add(Code::MOL0401, target.span, "`" + first->text + "` is a let");
    } else if (!home) {
      d_.add(Code::MOL0402, target.span, "state `" + name + "` is written in its own on and action, or a screen's action: send it an event");
    } else {
      const Type* type = check(target);
      if (value != nullptr) expect(*value, type);
      return;
    }
    if (value != nullptr) settled(*value);
    return;
  }
  if (kinds_.count(name) != 0 || faces_.count(name) != 0) {
    d_.add(Code::MOL0402, target.span, "`" + name + "` is written only inside it: send an event");
    if (value != nullptr) settled(*value);
    return;
  }
  Decl* member = find_member(name);
  if (member == nullptr) {
    const Type* type = check(target);
    if (type->kind != TK::Error) d_.add(Code::MOL0410, target.span, "`" + format_expr(target) + "` can't be written");
    if (value != nullptr) settled(*value);
    return;
  }
  switch (member->kind) {
    case DK::Let:
      if (member_type(*member)->kind == TK::Row || member_type(*member)->kind == TK::Optional) {
        const Type* type = member_type(*member);
        const Type* row = type->kind == TK::Optional ? type->elem : type;
        if (row->kind == TK::Row && !direct) {
          d_.add(Code::MOL0403, target.span, "`" + name + "` is another row: send it an event");
          if (value != nullptr) settled(*value);
          return;
        }
      }
      d_.add(Code::MOL0401, target.span, "`" + name + "` is a let");
      if (value != nullptr) settled(*value);
      return;
    case DK::Key:
    case DK::In:
    case DK::Art:
      d_.add(Code::MOL0410, target.span, "`" + name + "` is fixed at spawn");
      if (value != nullptr) settled(*value);
      return;
    case DK::Var:
      break;
    default:
      d_.add(Code::MOL0410, target.span, "`" + name + "` can't be written");
      if (value != nullptr) settled(*value);
      return;
  }
  if (!in_write_place) {
    d_.add(Code::MOL0402, target.span, "`" + name + "` is written only in a rule or on of its own kind");
    if (value != nullptr) settled(*value);
    return;
  }
  const Type* type = check(target);
  // A write changes the path, so what was known about it no longer holds.
  std::string path = path_of(target);
  std::vector<std::string> kept;
  for (const std::string& fact : c_.facts) {
    if (fact != path && fact.rfind(path + ".", 0) != 0) kept.push_back(fact);
  }
  size_t count = kept.size();
  bool changed = count != c_.facts.size();
  if (type->kind != TK::Error && target.unwrap) type = t_.optional(type);
  if (value != nullptr) expect(*value, type);
  if (changed) c_.facts = std::move(kept);
}

ExprP Checker::shorthand(const FieldInit& f) {
  auto e = std::make_unique<Expr>();
  e->kind = EK::Name;
  e->span = f.span;
  e->text = f.name;
  return e;
}

bool Checker::event_fields(Stmt& s, Decl& event, bool to_row) {
  std::map<std::string, Param*> params;
  for (Param& p : event.params) params[p.name] = &p;
  std::map<std::string, bool> given;
  for (FieldInit& f : s.fields) {
    auto it = params.find(f.name);
    if (it == params.end()) {
      d_.add(Code::MOL0413, f.span, "event `" + event.name + "` has no field `" + f.name + "`");
      return false;
    }
    if (given[f.name]) {
      d_.add(Code::MOL0413, f.span, "`" + f.name + "` is given twice");
      return false;
    }
    given[f.name] = true;
    if (!f.value) f.value = shorthand(f);
    expect(*f.value, param_type(*it->second));
  }
  for (Param& p : event.params) {
    if (given[p.name] || (to_row && p.name == "id")) continue;
    d_.add(Code::MOL0413, s.span, "missing field `" + p.name + "`");
    return false;
  }
  return true;
}

void Checker::send(Stmt& s) {
  if (c_.where != Where::Rule && c_.where != Where::On) {
    d_.add(Code::MOL0411, s.span, "send runs only in a rule or on");
  }
  Decl* event = named(events_, s.name, s.span);
  if (event == nullptr) {
    d_.add(Code::MOL0208, s.span, "`" + s.name + "` isn't an event");
    return;
  }
  s.event = event;
  bool to_row = true;
  bool handled = false;
  if (s.a->kind == EK::Name && states_.count(s.a->text) != 0) {
    to_row = false;
    Decl* state = named(states_, s.a->text, s.a->span);
    s.a->ref = Ref::State;
    s.a->decl = state;
    for (DeclP& m : state->members) {
      if (m->kind == DK::On && !m->aside && m->name == s.name) handled = handled || named(events_, m->name, m->span) == event;
    }
  } else {
    Decl* id = any_named(types_, "Id");
    const Type* type = settled(*s.a);
    if (type->kind == TK::Error) return;
    // A kind keyed by a small number takes sends by that number.
    bool key_type = false;
    for (auto& [name, same] : kinds_) {
      for (Decl* kind : same) {
        for (DeclP& m : kind->members) key_type = key_type || (m->kind == DK::Key && m->vtype == type && type->kind == TK::Int);
      }
    }
    if (id != nullptr && type != t_.of_decl(TK::Struct, id) && !key_type) {
      d_.add(Code::MOL0301, s.a->span, "a send targets a state or a row's key, and this is " + type->name);
      return;
    }
    for (auto& [name, same] : kinds_) {
      for (Decl* kind : same) {
        for (DeclP& m : kind->members) {
          if (m->kind == DK::On && !m->aside && m->name == s.name) handled = handled || named(events_, m->name, m->span) == event;
        }
      }
    }
  }
  if (!handled) d_.add(Code::MOL0412, s.span, "nothing has `on " + s.name + "` there");
  event_fields(s, *event, to_row);
}

Decl* Checker::spawn_fields(const Span& span, const std::string& kind_name, std::vector<FieldInit>& fields) {
  Decl* kind = named(kinds_, kind_name, span);
  if (kind == nullptr) {
    d_.add(Code::MOL0201, span, "`" + kind_name + "` isn't a kind");
    return nullptr;
  }
  if (kind->behaviour) {
    d_.add(Code::MOL1601, span, "a behaviour row comes from a level attachment, never spawn");
    return kind;
  }
  std::map<std::string, Decl*> needed;
  for (DeclP& m : kind->members) {
    if (m->kind == DK::Key || m->kind == DK::In) needed[m->name] = m.get();
  }
  std::map<std::string, bool> given;
  for (FieldInit& f : fields) {
    auto it = needed.find(f.name);
    if (it == needed.end()) {
      d_.add(Code::MOL0414, f.span, kind_name + " has no key or in field `" + f.name + "`");
      return kind;
    }
    if (given[f.name]) {
      d_.add(Code::MOL0414, f.span, "`" + f.name + "` is given twice");
      return kind;
    }
    given[f.name] = true;
    if (!f.value) f.value = shorthand(f);
    expect(*f.value, decl_type(*it->second));
  }
  for (auto& [name, decl] : needed) {
    if (!given[name]) {
      d_.add(Code::MOL0414, span, "missing field `" + name + "`");
      return kind;
    }
  }
  return kind;
}

void Checker::statement(Stmt& s) {
  switch (s.kind) {
    case SK::Let: {
      const Type* type = settled(*s.a);
      if (type->kind == TK::NoneLit) {
        d_.add(Code::MOL0311, s.a->span, "a let can't start as a bare none");
        type = t_.error();
      }
      declare_local(s.name, type, false, s.span);
      if (is_int(type) && s.a->type != nullptr) {
        c_.locals.back().has_bounds = true;
        c_.locals.back().bounds = bounds(*s.a);
      }
      break;
    }
    case SK::Return: {
      if (c_.where != Where::Fn) {
        d_.add(Code::MOL0417, s.span, "only a fn returns");
        settled(*s.a);
        break;
      }
      const Type* want = c_.piece != nullptr && c_.piece->ret ? resolve(*c_.piece->ret) : nullptr;
      expect(*s.a, want);
      default_type(*s.a);
      note_return(*s.a);
      break;
    }
    case SK::If: {
      condition(*s.a);
      size_t mark = c_.facts.size();
      facts_of(*s.a, true, c_.facts);
      block(s.then_block);
      c_.facts.resize(mark);
      if (s.has_else) {
        facts_of(*s.a, false, c_.facts);
        block(s.else_block);
        c_.facts.resize(mark);
      }
      break;
    }
    case SK::For: {
      const Type* type = settled(*s.a);
      const Type* elem = t_.error();
      if (type->kind == TK::List || type->kind == TK::Array) {
        elem = type->elem;
      } else if (type->kind == TK::Query) {
        elem = t_.of_decl(TK::Row, type->decl);
      } else if (type->kind != TK::Error) {
        d_.add(Code::MOL0316, s.a->span, type->name + " can't be walked");
      }
      push_scope();
      declare_local(s.name, elem, false, s.span);
      block(s.then_block);
      pop_scope();
      break;
    }
    case SK::Assign:
      assign(*s.a, s.b.get(), s.span);
      default_type(*s.b);
      break;
    case SK::Send:
      send(s);
      break;
    case SK::Spawn:
      if (c_.where != Where::Rule && c_.where != Where::On) d_.add(Code::MOL0411, s.span, "spawn runs only in a rule or on");
      s.event = spawn_fields(s.span, s.name, s.fields);
      break;
    case SK::Lose:
      check_lose(s);
      break;
    case SK::End:
      if ((c_.where != Where::Rule && c_.where != Where::On) || c_.owner == nullptr || c_.owner->kind != DK::Kind) {
        d_.add(Code::MOL0411, s.span, "end runs only in a rule or on of a kind");
      }
      break;
  }
}

}  // namespace molten
