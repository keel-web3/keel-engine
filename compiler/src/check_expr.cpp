// Expression types. A number with no type yet takes one from what's around it.
#include <cerrno>
#include <cstdlib>

#include "checker.hpp"
#include "format.hpp"

namespace molten {

std::string path_of(const Expr& e) {
  switch (e.kind) {
    case EK::Name: return e.text;
    case EK::Paren: return path_of(*e.kids[0]);
    case EK::Field: {
      std::string base = path_of(*e.kids[0]);
      return base.empty() ? "" : base + "." + e.text;
    }
    default: return "";
  }
}

void facts_of(const Expr& cond, bool truth, std::vector<std::string>& out) {
  switch (cond.kind) {
    case EK::Paren:
      facts_of(*cond.kids[0], truth, out);
      break;
    case EK::Unary:
      if (cond.text == "!") facts_of(*cond.kids[0], !truth, out);
      break;
    case EK::Name:
    case EK::Field:
      if (truth) out.push_back(path_of(cond));
      break;
    case EK::Binary:
      if (cond.text == "and" && truth) {
        facts_of(*cond.kids[0], true, out);
        facts_of(*cond.kids[1], true, out);
      } else if (cond.text == "or" && !truth) {
        facts_of(*cond.kids[0], false, out);
        facts_of(*cond.kids[1], false, out);
      } else if ((cond.text == "!=" && truth) || (cond.text == "==" && !truth)) {
        if (cond.kids[1]->kind == EK::None) {
          std::string path = path_of(*cond.kids[0]);
          if (!path.empty()) out.push_back(path);
        }
      }
      break;
    default:
      break;
  }
}

// `negated`: the literal sits under a unary minus, so it can reach the type's lowest value, one past its highest.
void Checker::literal_range(Expr& e, const Type* type, bool negated) {
  if (type->kind != TK::Int) return;
  errno = 0;
  if (type->frac > 0) {
    double scaled = std::strtod(e.text.c_str(), nullptr) * double(1 << type->frac);
    if (scaled > (negated ? 32768 : 32767)) d_.add(Code::MOL0305, e.span, "`" + e.text + "` doesn't fit in " + type->name);
    literal_held(e, type);
    return;
  }
  if (type->ranged) return;  // write_rules has these, and a sum's literals needn't be in its range.
  unsigned long long value = std::strtoull(e.text.c_str(), nullptr, 0);
  unsigned long long max = type->is_signed ? (1ull << (type->bits - 1)) - (negated ? 0 : 1) : (type->bits == 64 ? ~0ull : (1ull << type->bits) - 1);
  if (errno != 0 || value > max) d_.add(Code::MOL0305, e.span, "`" + e.text + "` doesn't fit in " + type->name);
}

void Checker::settle(Expr& e, const Type* type) {
  if (e.type == nullptr || !is_flex(e.type) || is_flex(type)) return;
  if (e.type->kind == TK::FloatLit && type->kind == TK::Int && type->frac == 0) {
    d_.add(Code::MOL0301, e.span, "this is a real number, and " + type->name + " is needed here");
    return;
  }
  bool real_inside = type->kind == TK::Float;
  e.type = type;
  if (e.kind == EK::Float) literal_range(e, type);
  if (e.kind == EK::Name && e.ref == Ref::Builtin && e.text == "tick" && type->kind == TK::Int && type->bits < 64) {
    d_.add(Code::MOL0310, e.span, "`tick` doesn't fit in " + type->name + ": it would wrap. Use i64, or write the conversion if that's meant");
  }
  switch (e.kind) {
    case EK::Int:
      if (!real_inside) literal_range(e, type);
      else literal_held(e, type);
      break;
    case EK::Unary:
      if (e.text == "-" && (e.kids[0]->kind == EK::Int || e.kids[0]->kind == EK::Float) && !real_inside && (e.kids[0]->kind == EK::Int || type->frac > 0)) {
        e.kids[0]->type = type;
        literal_range(*e.kids[0], type, true);
        break;
      }
      settle(*e.kids[0], type);
      break;
    case EK::Paren:
      settle(*e.kids[0], type);
      break;
    case EK::Binary:
      if (type->frac > 0 && (e.text == "^" || e.text == "&" || e.text == "|" || e.text == "xor" || e.text == "<<" || e.text == ">>")) {
        d_.add(Code::MOL0325, e.span, "`" + e.text + "` has no meaning on " + type->name + ": its raw bits aren't its value");
      }
      settle(*e.kids[0], type);
      if (e.text != "^" && e.text != "<<" && e.text != ">>") settle(*e.kids[1], type);
      if (e.text == "<<" || e.text == ">>") shift_count(e, type);
      folded_fits(e, type);
      break;
    case EK::If:
      settle(*e.kids[1], type);
      settle(*e.kids[2], type);
      break;
    case EK::Fold:
      if (e.text == "fold") settle(*e.kids[3], type);
      if (e.text != "list" && e.text != "join") settle(*e.kids[2], type);
      break;
    case EK::Call:
      for (size_t i = 1; i < e.kids.size(); i += 1) {
        if (e.ref == Ref::Builtin && (e.text == "min" || e.text == "max" || e.text == "abs" || e.text == "clamp")) settle(*e.kids[i], type);
      }
      if (e.ref == Ref::Builtin && e.text == "round" && type->kind == TK::Int) {
        const std::string inner = format_expr(*e.kids[1]);
        d_.add(Code::MOL0319, e.span, "`" + format_expr(e) + "` can leave " + type->name + ": say what happens, as in `" + (type->frac > 0 ? type->name + "(f64(round(" + inner + ")), near)" : type->name + "(" + inner + ", round)") + "`");
        number_fix(e.span, type->frac > 0 ? type->name + "(f64(round(" + inner + ")), near)" : type->name + "(" + inner + ", round)");
      }
      break;
    default:
      break;
  }
}

// tick is an i64 unless something wider or real asks otherwise, so an unsettled sum with it in is too.
static bool mentions_tick(const Expr& e) {
  if (e.kind == EK::Name && e.ref == Ref::Builtin && e.text == "tick") return true;
  for (const ExprP& kid : e.kids) {
    if (mentions_tick(*kid)) return true;
  }
  return false;
}

void Checker::default_type(Expr& e) {
  if (e.type == nullptr) return;
  if (e.type->kind == TK::IntLit) settle(e, mentions_tick(e) ? t_.i64() : t_.i32());
  if (e.type->kind == TK::FloatLit) settle(e, t_.num());
}

const Type* Checker::settled(Expr& e, const Type* want) {
  const Type* type = check(e, want);
  (void)type;
  default_type(e);
  return e.type;
}

const Type* Checker::expect(Expr& e, const Type* want) {
  const Type* have = check(e, want);
  coerce(e, have, want);
  return want;
}

void Checker::coerce(Expr& e, const Type* have, const Type* want) {
  if (want != nullptr && have == want && holds_range(want)) write_rules(e, want);  // A literal took the range as it was checked.
  if (want == nullptr || have == want) return;
  if (have->kind == TK::Error || want->kind == TK::Error) return;
  if (want->kind == TK::Any) {
    default_type(e);
    return;
  }
  const Type* target = want->kind == TK::Optional ? want->elem : want;
  if (is_flex(have) && is_numeric(target)) {
    settle(e, target);
    if (holds_range(target)) write_rules(e, target);
    return;
  }
  if (holds_range(target) && is_int(have)) {
    write_rules(e, target);
    return;
  }
  if (want->kind == TK::Optional) {
    if (have->kind == TK::NoneLit || have == want->elem) return;
    if (widens_to(have, want->elem)) {
      narrow_sum(e, want->elem);
      return;
    }
  }
  if (have->kind == TK::NoneLit) {
    d_.add(Code::MOL0311, e.span, want->name + " can't hold none");
    return;
  }
  if (widens_to(have, want)) {
    narrow_sum(e, want);
    return;
  }
  if (have->kind == TK::Optional && have->elem == want) {
    d_.add(Code::MOL0306, e.span, "`" + format_expr(e) + "` may be none");
    return;
  }
  if (is_numeric(have) && is_numeric(want) && have->kind == want->kind) {
    d_.add(Code::MOL0310, e.span, have->name + " doesn't always fit in " + want->name);
    return;
  }
  if (is_numeric(have) && is_numeric(want)) {
    d_.add(Code::MOL0302, e.span, have->name + " isn't " + want->name);
    return;
  }
  d_.add(Code::MOL0301, e.span, "this is " + have->name + ", and " + want->name + " is needed here");
}

void Checker::condition(Expr& e) {
  const Type* type = settled(e);
  if (type->kind == TK::Error || type->kind == TK::Bool || type->kind == TK::Optional) return;
  d_.add(Code::MOL0303, e.span, "this is " + type->name + ", not bool");
}

const Type* Checker::apply_facts(Expr& e, const Type* type) {
  if (type->kind != TK::Optional) return type;
  std::string path = path_of(e);
  if (path.empty()) return type;
  for (const std::string& fact : c_.facts) {
    if (fact == path) {
      e.unwrap = true;
      return type->elem;
    }
  }
  return type;
}

const Type* Checker::check(Expr& e, const Type* want) {
  const Type* type = t_.error();
  const Type* number_want = want != nullptr && want->kind == TK::Optional ? want->elem : want;
  bool want_number = number_want != nullptr && is_numeric(number_want) && !is_flex(number_want);
  switch (e.kind) {
    case EK::Int:
      e.type = t_.int_lit();
      if (want_number) settle(e, number_want);
      return e.type;
    case EK::Float:
      e.type = t_.float_lit();
      if (want_number && (number_want->kind == TK::Float || number_want->frac > 0)) settle(e, number_want);
      return e.type;
    case EK::Str:
      for (ExprP& part : e.parts) settled(*part);
      type = t_.text();
      break;
    case EK::Bool:
      type = t_.bool_type();
      break;
    case EK::None:
      if (has_none_member(want)) {
        e.ref = Ref::Enum;
        type = want;
        break;
      }
      type = want != nullptr && want->kind == TK::Optional ? want : t_.none_lit();
      break;
    case EK::Self:
      if (c_.owner != nullptr && c_.owner->kind == DK::Kind) {
        type = t_.of_decl(TK::KindRow, c_.owner);
      } else {
        d_.add(Code::MOL0416, e.span, "`self` is only for rows");
      }
      break;
    case EK::Name:
      type = check_name(e, want);
      break;
    case EK::Field:
      type = check_field(e);
      break;
    case EK::Index:
      type = check_index(e);
      break;
    case EK::Call:
      type = check_call(e, want);
      break;
    case EK::Unary:
      if (e.text == "!") {
        condition(*e.kids[0]);
        type = t_.bool_type();
      } else {
        // A literal stays open here, so settling this whole `-n` can let it reach the type's lowest value.
        bool literal = e.kids[0]->kind == EK::Int || e.kids[0]->kind == EK::Float;
        type = check(*e.kids[0], literal ? nullptr : want);
        if (type->kind == TK::Int && !type->is_signed) {
          d_.add(Code::MOL0301, e.span, "can't negate unsigned " + type->name);
          type = t_.error();
        } else if (!is_numeric(type) && type->kind != TK::Vec3 && type->kind != TK::Error) {
          d_.add(Code::MOL0301, e.span, "can't negate " + type->name);
          type = t_.error();
        }
      }
      break;
    case EK::Binary:
      type = check_binary(e, want);
      break;
    case EK::If:
      type = check_if(e, want);
      break;
    case EK::Paren:
      type = check(*e.kids[0], want);
      break;
    case EK::Fold:
      type = check_fold(e, want);
      break;
    case EK::InRange: {
      const Type* value = check(*e.kids[0]);
      const Type* low = check(*e.kids[1], is_flex(value) ? nullptr : value);
      const Type* high = check(*e.kids[2], is_flex(value) ? nullptr : value);
      if (!is_numeric(value) || !is_numeric(low) || !is_numeric(high)) {
        if (value->kind != TK::Error && low->kind != TK::Error && high->kind != TK::Error) d_.add(Code::MOL0301, e.span, "`in` needs numbers");
      } else {
        join_numbers(*e.kids[0], *e.kids[1], e.kids[1]->span, nullptr);
        join_numbers(*e.kids[0], *e.kids[2], e.kids[2]->span, nullptr);
        default_type(*e.kids[0]);
        default_type(*e.kids[1]);
        default_type(*e.kids[2]);
      }
      type = t_.bool_type();
      break;
    }
    case EK::Arrow:
      d_.add(Code::MOL0116, e.span, "a `=>` test can only be passed to a query");
      break;
  }
  e.type = type;
  track_range(e, type);
  return type;
}

bool Checker::bound_value(const std::string& name) const {
  for (const Local& l : c_.locals) {
    if (l.name == name) return true;
  }
  if (c_.row_face != nullptr) {
    for (DeclP& m : c_.row_face->members) {
      if (m->name == name) return true;
    }
  }
  if (find_member(name) != nullptr) return true;
  if (c_.module != nullptr && module_names_.count(c_.module->short_name + "." + name) != 0) return true;
  return states_.count(name) != 0 || faces_.count(name) != 0 || stub_consts_.count(name) != 0 || spaces_.count(name) != 0 ||
         screens_.count(name) != 0 || name == "tick" || name == "TICK" || name == "inf" || name == "nan";
}

const Type* Checker::check_name(Expr& e, const Type* want) {
  const std::string& name = e.text;
  // `now`: seconds since the run started, from the wall clock, as an f64. Only where the game isn't deterministic.
  if (name == "now") {
    if (live_read(true, e.span)) return t_.error();
    e.ref = Ref::Builtin;
    return t_.f64();
  }
  if (name == "entropy") {
    d_.add(Code::MOL0314, e.span, "`entropy` is a fn: call it, as `entropy()`");
    return t_.error();
  }
  if (banned_use(name, e.span, false)) return t_.error();
  // A bare enum member reads by what's needed here.
  const Type* enum_want = want != nullptr && want->kind == TK::Optional ? want->elem : want;
  if (enum_want != nullptr && enum_want->kind == TK::Enum) {
    for (const std::string& member : enum_want->decl->names) {
      if (member == name) {
        e.ref = Ref::Enum;
        return enum_want;
      }
    }
  }
  if (c_.row_face != nullptr) {
    for (DeclP& m : c_.row_face->members) {
      if (m->name == name) {
        e.ref = Ref::Member;
        return decl_type(*m);
      }
    }
  }
  for (size_t i = c_.locals.size(); i > 0; i -= 1) {
    const Local& l = c_.locals[i - 1];
    if (l.name == name) {
      e.ref = l.is_param ? Ref::Param : Ref::Local;
      return apply_facts(e, l.type);
    }
  }
  if (Decl* m = find_member(name)) {
    e.ref = Ref::Member;
    e.decl = m;
    return apply_facts(e, member_type(*m));
  }
  if (c_.module != nullptr) {
    auto it = module_names_.find(c_.module->short_name + "." + name);
    if (it != module_names_.end() && it->second->kind == DK::Const) {
      e.ref = Ref::Const;
      e.decl = it->second;
      note_read(e.decl);
      return decl_type(*it->second);
    }
    if (it != module_names_.end()) {
      d_.add(Code::MOL0314, e.span, "`" + name + "` is a fn: call it");
      return t_.error();
    }
  }
  if (Decl* s = named(states_, name, e.span)) {
    if (c_.where == Where::Fn) {
      d_.add(Code::MOL0318, e.span, "pure code can't read state `" + name + "`");
      return t_.error();
    }
    e.ref = Ref::State;
    e.decl = s;
    return t_.of_decl(TK::Struct, s);
  }
  if (Decl* f = named(faces_, name, e.span)) {
    if (c_.where == Where::Fn) {
      d_.add(Code::MOL0318, e.span, "pure code can't read rows");
      return t_.error();
    }
    if (!face_here(*f, e.span, true)) return t_.error();
    e.ref = Ref::Face;
    e.decl = f;
    return t_.of_decl(TK::Query, f);
  }
  if (auto s = stub_consts_.find(name); s != stub_consts_.end()) {
    reach(*s->second, e.span);
    e.ref = Ref::Stub;
    e.decl = s->second;
    return decl_type(*s->second);
  }
  if (Decl* s = named(spaces_, name, e.span)) {
    e.ref = Ref::Space;
    e.decl = s;
    return t_.of_decl(TK::Space, s);
  }
  if (screens_.count(name) != 0) {
    if (c_.sim) {
      d_.add(Code::MOL0408, e.span, "sim code can't read screen `" + name + "`");
    } else {
      d_.add(Code::MOL0301, e.span, "`" + name + "` is a screen, not a value");
    }
    return t_.error();
  }
  if (name == "tick") {
    if (c_.where == Where::Fn) {
      d_.add(Code::MOL0318, e.span, "pure code can't read the tick");
      return t_.error();
    }
    e.ref = Ref::Builtin;
    return t_.int_lit();
  }
  if (name == "TICK") {
    e.ref = Ref::Builtin;
    return t_.int_lit();
  }
  if (name == "inf" || name == "nan") {
    e.ref = Ref::Builtin;
    return t_.float_lit();
  }
  if (name == "zeros") {
    e.ref = Ref::Builtin;
    if (want != nullptr && want->kind == TK::Array) return want;
    d_.add(Code::MOL0301, e.span, "`zeros` fills an array, and no array is needed here");
    return t_.error();
  }
  if (name == "any" || name == "unit") {
    if (c_.where != Where::Always) {
      d_.add(Code::MOL0312, e.span, "`" + name + "` is only for always lines");
      return t_.error();
    }
    e.ref = Ref::Builtin;
    if (name == "unit") return t_.vec3();
    return want != nullptr ? want : t_.any();
  }
  if (name == "it") {
    d_.add(Code::MOL0201, e.span, "`it` only exists inside `spawn Kind each list { ... }`");
    return t_.error();
  }
  d_.add(Code::MOL0201, e.span, "`" + name + "` isn't declared");
  return t_.error();
}

const Type* Checker::check_field(Expr& e) {
  Expr& base = *e.kids[0];
  // `a.b` where `a` isn't a value is a namespace.
  if (base.kind == EK::Name && !bound_value(base.text)) {
    if (banned_use(base.text, base.span, false) || banned_use(e.text, e.span, true)) return t_.error();
    std::string full = base.text + "." + e.text;
    if (auto it = stub_consts_.find(full); it != stub_consts_.end()) {
      reach(*it->second, e.span);
      e.ref = Ref::Stub;
      e.decl = it->second;
      return decl_type(*it->second);
    }
    if (known_namespace(base.text)) {
      if (modules_.count(base.text) != 0 && used_module(base.text) == nullptr) {
        d_.add(Code::MOL0204, base.span, "add `use` for module `" + base.text + "`");
        return t_.error();
      }
      auto it = module_names_.find(full);
      if (it != module_names_.end() && it->second->kind == DK::Const) {
        e.ref = Ref::Const;
        e.decl = it->second;
        note_read(e.decl);
        return decl_type(*it->second);
      }
      d_.add(Code::MOL0201, e.span, "`" + full + "` isn't declared");
      return t_.error();
    }
    check(base);
    return t_.error();
  }
  const Type* type = check(base);
  if (type->kind == TK::Error) return type;
  if (banned_use(e.text, e.span, true)) return t_.error();
  return apply_facts(e, field_of(e, type));
}

const Type* Checker::field_of(Expr& e, const Type* base) {
  const std::string& name = e.text;
  auto unknown = [&]() {
    d_.add(Code::MOL0206, e.span, base->name + " has no field `" + name + "`");
    return t_.error();
  };
  switch (base->kind) {
    case TK::Vec3:
      if (name == "x" || name == "y" || name == "z") return t_.f64();
      return unknown();
    case TK::Struct: {
      Decl& d = *base->decl;
      if (d.kind == DK::State) {
        if (Decl* m = find_in(&d, name)) {
          e.decl = m;
          e.ref = Ref::Member;
          Ctx saved = c_;
          const Type* type = member_type(*m);
          c_ = std::move(saved);
          return type;
        }
        return unknown();
      }
      for (DeclP& m : d.members) {
        if (m->name == name) return decl_type(*m);
      }
      for (Param& p : d.params) {
        if (p.name == name) return param_type(p);
      }
      return unknown();
    }
    case TK::Recipe: {
      for (DeclP& m : base->decl->members) {
        if (m->kind != DK::Identity) continue;
        m->owner = base->decl;
        if (m->visit == 0) {
          Module* module = c_.module;
          Ctx saved = std::move(c_);
          c_ = ctx_for(base->decl, nullptr, module);
          const Type* type = settled(*m->value);
          c_ = std::move(saved);
          m->vtype = type;
          m->visit = 2;
        }
        return field_of(e, m->vtype);
      }
      return unknown();
    }
    case TK::Row: {
      if (name == "key") {
        Decl* key = face_key(*base->decl);
        if (key == nullptr) {
          d_.add(Code::MOL0431, e.span, "no kind that joins " + base->decl->name + " has a key, so its rows have none");
          return t_.error();
        }
        return decl_type(*key);
      }
      for (DeclP& m : base->decl->members) {
        if (m->name == name) return decl_type(*m);
      }
      return unknown();
    }
    case TK::KindRow: {
      if (Decl* m = find_in(base->decl, name)) {
        e.ref = Ref::Member;
        e.decl = m;
        return member_type(*m);
      }
      return unknown();
    }
    case TK::List:
    case TK::Array:
    case TK::Query:
      if (name == "count") return t_.i32();
      return unknown();
    case TK::Optional:
      d_.add(Code::MOL0306, e.kids[0]->span, "`" + format_expr(*e.kids[0]) + "` may be none");
      return t_.error();
    default:
      return unknown();
  }
}

const Type* Checker::check_index(Expr& e) {
  const Type* base = check(*e.kids[0]);
  const Type* index = settled(*e.kids[1]);
  if (base->kind == TK::Error || index->kind == TK::Error) return t_.error();
  if (base->kind != TK::Array && base->kind != TK::List) {
    d_.add(Code::MOL0315, e.span, base->name + " can't be indexed");
    return t_.error();
  }
  if (!is_int(index)) {
    d_.add(Code::MOL0315, e.kids[1]->span, "an index is an integer, not " + index->name);
    return t_.error();
  }
  return base->elem;
}

const Type* Checker::join_numbers(Expr& l, Expr& r, const Span& span, const Type* want) {
  const Type* a = l.type;
  const Type* b = r.type;
  if (a->kind == TK::Error || b->kind == TK::Error) return t_.error();
  if (is_flex(a) && is_flex(b)) return a->kind == TK::IntLit && b->kind == TK::IntLit ? a : t_.float_lit();
  auto mismatch = [&]() {
    d_.add(Code::MOL0302, span, a->name + " and " + b->name + " don't mix");
    return t_.error();
  };
  if (is_flex(a) || is_flex(b)) {
    Expr& flex = is_flex(a) ? l : r;
    const Type* fixed = is_flex(a) ? b : a;
    if (flex.type->kind == TK::FloatLit && fixed->kind == TK::Int && fixed->frac == 0) return mismatch();
    if (holds_range(fixed)) {
      settle(flex, fixed->frac > 0 ? t_.range(-(Exact(1) << 62), Exact(1) << 62, fixed->frac) : t_.i64());
      return fixed;
    }
    const Type* out = want != nullptr && is_numeric(want) && !is_flex(want) && widens_to(fixed, want) ? want : fixed;
    settle(flex, out);
    return out;
  }
  if (a == b) return a;
  if (a->kind != b->kind) return mismatch();
  if (holds_range(a) || holds_range(b)) {
    // Worked out exactly: the sum's own range is what's tracked, so neither side wraps. The storage is 64 bits.
    Bounds x = bounds_of(a), y = bounds_of(b);
    if (a->frac != b->frac || x.hi >= (Exact(1) << 63) || y.hi >= (Exact(1) << 63)) return mismatch();
    return holds_range(a) ? a : b;
  }
  if (widens_to(a, b)) {
    narrow_sum(l, b);
    return b;
  }
  if (widens_to(b, a)) {
    narrow_sum(r, a);
    return a;
  }
  return mismatch();
}

const Type* Checker::check_arith(Expr& e, const Type* want) {
  Expr& l = *e.kids[0];
  Expr& r = *e.kids[1];
  const Type* pass = want != nullptr && is_numeric(want) ? want : nullptr;
  // `/` is always real division, so an integer around it can't take its type from it.
  if (e.text == "/" && pass != nullptr && pass->kind == TK::Int) pass = nullptr;
  const Type* a = check(l, pass);
  const Type* b = check(r, is_flex(a) || !is_numeric(a) ? pass : a);
  if (is_flex(a) && !is_flex(b) && is_numeric(b)) a = l.type;
  if (a->kind == TK::Error || b->kind == TK::Error) return t_.error();
  if (a->kind == TK::Vec3 || b->kind == TK::Vec3) {
    bool both = a->kind == TK::Vec3 && b->kind == TK::Vec3;
    bool add = e.text == "+" || e.text == "-";
    if (add && !both) {
      d_.add(Code::MOL0301, e.span, "`" + e.text + "` needs Vec3 on both sides");
      return t_.error();
    }
    if (!add && (both || (e.text == "/" && a->kind != TK::Vec3))) {
      d_.add(Code::MOL0301, e.span, "`" + e.text + "` needs a Vec3 and a real number");
      return t_.error();
    }
    if (!both) {
      Expr& other = a->kind == TK::Vec3 ? r : l;
      if (is_flex(other.type)) settle(other, t_.f64());
      if (!is_float(other.type)) {
        d_.add(Code::MOL0302, other.span, "a Vec3 scales by a real number, not " + other.type->name);
        return t_.error();
      }
    }
    return t_.vec3();
  }
  if (!is_numeric(a) || !is_numeric(b)) {
    const Expr& bad = is_numeric(a) ? r : l;
    const Type* wrong = is_numeric(a) ? b : a;
    if (wrong->kind == TK::Optional) {
      d_.add(Code::MOL0306, bad.span, "`" + format_expr(bad) + "` may be none");
    } else {
      d_.add(Code::MOL0301, e.span, "`" + e.text + "` needs numbers, and this is " + wrong->name);
    }
    return t_.error();
  }
  const Type* joined = join_numbers(l, r, e.span, e.text == "/" ? nullptr : want);
  if (e.text != "/" || joined->kind == TK::Error) return joined;
  if (joined->frac > 0 && count_is_zero(r)) d_.add(Code::MOL0324, r.span, "this divides by 0, and the answer would be 0 on every target");
  // Integers divide as real numbers: tick / TICK is seconds, not whole seconds.
  if (is_flex(joined)) return t_.float_lit();
  if (joined->frac > 0) return joined;
  return is_int(joined) ? t_.num() : joined;
}

const Type* Checker::check_bits(Expr& e, const Type* want) {
  Expr& l = *e.kids[0];
  Expr& r = *e.kids[1];
  bool shift = e.text == "<<" || e.text == ">>";
  const Type* pass = want != nullptr && want->kind == TK::Int ? want : nullptr;
  const Type* a = check(l, pass);
  const Type* b = check(r, shift ? nullptr : (is_flex(a) ? pass : a));
  if (a->kind == TK::Error || b->kind == TK::Error) return t_.error();
  if (!is_int(a) || !is_int(b)) {
    d_.add(Code::MOL0301, e.span, "`" + e.text + "` needs integers");
    return t_.error();
  }
  if (a->frac > 0 || b->frac > 0) {
    d_.add(Code::MOL0325, e.span, "`" + e.text + "` has no meaning on " + (a->frac > 0 ? a : b)->name + ": its raw bits aren't its value");
    return t_.error();
  }
  if (shift) {
    default_type(r);
    if (a->kind == TK::Int && r.kind == EK::Int && std::strtoull(r.text.c_str(), nullptr, 0) >= static_cast<unsigned long long>(a->bits)) {
      d_.add(Code::MOL0313, r.span, a->name + " is " + std::to_string(a->bits) + " bits");
    }
    shift_count(e, a);
    return a;
  }
  return join_numbers(l, r, e.span, want);
}

const Type* Checker::check_power(Expr& e, const Type* want) {
  Expr& base = *e.kids[0];
  Expr& exponent = *e.kids[1];
  const Type* type = check(base, want != nullptr && is_numeric(want) ? want : nullptr);
  const Type* power = check(exponent, nullptr);
  if (type->kind == TK::Error || power->kind == TK::Error) return t_.error();
  if (!is_int(power)) {
    d_.add(Code::MOL0307, exponent.span, "the exponent is " + power->name);
    return t_.error();
  }
  default_type(exponent);
  if (!is_numeric(type)) {
    d_.add(Code::MOL0301, base.span, "`^` needs a number");
    return t_.error();
  }
  if (type->frac > 0) {
    d_.add(Code::MOL0325, e.span, "`^` has no meaning on " + type->name + ": multiply instead");
    return t_.error();
  }
  return type;
}

// An enum may have a member called none. An optional of one still means "no value" by a bare none.
bool Checker::has_none_member(const Type* t) const {
  if (t == nullptr || t->kind != TK::Enum) return false;
  return std::find(t->decl->names.begin(), t->decl->names.end(), "none") != t->decl->names.end();
}

const Type* Checker::check_equal(Expr& e) {
  Expr& l = *e.kids[0];
  Expr& r = *e.kids[1];
  if (r.kind == EK::None || l.kind == EK::None) {
    Expr& value = r.kind == EK::None ? l : r;
    Expr& none = r.kind == EK::None ? r : l;
    // Compare the stored optional, even where it's already known to hold a value.
    std::vector<std::string> facts = std::move(c_.facts);
    c_.facts.clear();
    const Type* type = check(value);
    c_.facts = std::move(facts);
    none.type = type;
    if (has_none_member(type)) none.ref = Ref::Enum;
    else if (type->kind != TK::Optional && type->kind != TK::Error) d_.add(Code::MOL0311, value.span, type->name + " can't be none");
    return t_.bool_type();
  }
  const Type* a = check(l);
  const Type* b = check(r, is_flex(a) ? nullptr : a);
  if (is_flex(a) && !is_flex(b)) {
    check(l, b);
    a = l.type;
  }
  if (a->kind == TK::Error || b->kind == TK::Error) return t_.bool_type();
  if (is_numeric(a) && is_numeric(b)) {
    join_numbers(l, r, e.span, nullptr);
    default_type(l);
    default_type(r);
    return t_.bool_type();
  }
  if (a != b) d_.add(Code::MOL0301, e.span, "can't compare " + a->name + " with " + b->name);
  return t_.bool_type();
}

const Type* Checker::check_order(Expr& e) {
  Expr& l = *e.kids[0];
  Expr& r = *e.kids[1];
  const Type* a = check(l);
  const Type* b = check(r, is_flex(a) || !is_numeric(a) ? nullptr : a);
  if (a->kind == TK::Error || b->kind == TK::Error) return t_.bool_type();
  if (!is_numeric(a) || !is_numeric(b)) {
    const Expr& bad = is_numeric(a) ? r : l;
    const Type* wrong = is_numeric(a) ? b : a;
    if (wrong->kind == TK::Optional) {
      d_.add(Code::MOL0306, bad.span, "`" + format_expr(bad) + "` may be none");
    } else {
      d_.add(Code::MOL0301, e.span, "`" + e.text + "` needs numbers, and this is " + wrong->name);
    }
    return t_.bool_type();
  }
  join_numbers(l, r, e.span, nullptr);
  default_type(l);
  default_type(r);
  return t_.bool_type();
}

const Type* Checker::check_binary(Expr& e, const Type* want) {
  const std::string& op = e.text;
  if (op == "and" || op == "or") {
    condition(*e.kids[0]);
    size_t mark = c_.facts.size();
    if (op == "and") {
      facts_of(*e.kids[0], true, c_.facts);
    } else {
      facts_of(*e.kids[0], false, c_.facts);
    }
    condition(*e.kids[1]);
    c_.facts.resize(mark);
    return t_.bool_type();
  }
  if (op == "==" || op == "!=") return check_equal(e);
  if (op == "<" || op == "<=" || op == ">" || op == ">=") return check_order(e);
  const Type* type = op == "^" ? check_power(e, want) : op == "&" || op == "|" || op == "xor" || op == "<<" || op == ">>" ? check_bits(e, want) : check_arith(e, want);
  if (type->kind == TK::Int) folded_fits(e, type);
  return type;
}

const Type* Checker::check_if(Expr& e, const Type* want) {
  condition(*e.kids[0]);
  size_t mark = c_.facts.size();
  facts_of(*e.kids[0], true, c_.facts);
  const Type* a = check(*e.kids[1], want);
  c_.facts.resize(mark);
  facts_of(*e.kids[0], false, c_.facts);
  const Type* b = check(*e.kids[2], want);
  c_.facts.resize(mark);
  if (a->kind == TK::Error || b->kind == TK::Error) return t_.error();
  if (is_numeric(a) && is_numeric(b)) return join_numbers(*e.kids[1], *e.kids[2], e.span, want);
  if (a == b) return a;
  if (a->kind == TK::NoneLit) return t_.optional(b);
  if (b->kind == TK::NoneLit) return t_.optional(a);
  d_.add(Code::MOL0301, e.span, "the branches are " + a->name + " and " + b->name);
  return t_.error();
}

const Type* Checker::range_of(Expr& low, Expr& high) {
  check(low);
  check(high);
  const Type* joined = join_numbers(low, high, low.span, nullptr);
  if (joined->kind == TK::Error) return joined;
  if (!is_int(joined)) {
    d_.add(Code::MOL0301, low.span, "a loop range is integers");
    return t_.error();
  }
  default_type(low);
  default_type(high);
  return low.type;
}

// `fold(i in a..b, s = start, next)`: next is the value of s after turn i. It's one expression, so a turn with steps is a fn.
const Type* Checker::check_carry(Expr& e, const Type* want) {
  const Type* index = range_of(*e.kids[0], *e.kids[1]);
  Expr& start = *e.kids[3];
  const Type* state = check(start, want);
  if (state->kind == TK::NoneLit) {
    d_.add(Code::MOL0311, start.span, "a fold can't start as a bare none");
    return t_.error();
  }
  if (is_flex(state)) {
    if (want != nullptr && is_numeric(want)) settle(start, want);
    else default_type(start);
    state = start.type;
  }
  if (state->kind == TK::Error) return state;
  push_scope();
  declare_local(e.bind, index, false, e.span);
  declare_local(e.acc, state, false, e.span);
  expect(*e.kids[2], state);
  default_type(*e.kids[2]);
  pop_scope();
  return state;
}

const Type* Checker::check_fold(Expr& e, const Type* want) {
  if (e.text == "fold") return check_carry(e, want);
  const Type* index = range_of(*e.kids[0], *e.kids[1]);
  push_scope();
  declare_local(e.bind, index, false, e.span);
  bool builds = e.text == "list" || e.text == "join";
  const Type* inner = nullptr;
  if (builds && want != nullptr && want->kind == TK::List) inner = e.text == "list" ? want->elem : want;
  const Type* type = check(*e.kids[2], builds ? inner : want);
  if (builds) default_type(*e.kids[2]);
  type = builds ? e.kids[2]->type : type;
  pop_scope();
  if (type->kind == TK::Error) return type;
  if (e.text == "list") return t_.list(type);
  if (e.text == "join") {
    if (type->kind != TK::List) {
      d_.add(Code::MOL0301, e.kids[2]->span, "join needs a list each time round, and this is " + type->name);
      return t_.error();
    }
    return type;
  }
  if (!is_numeric(type)) {
    d_.add(Code::MOL0301, e.kids[2]->span, e.text + " needs numbers, and this is " + type->name);
    return t_.error();
  }
  if (holds_range(type) && (e.text == "sum" || e.text == "product")) {
    d_.add(Code::MOL0320, e.kids[2]->span, "a " + e.text + " of " + type->name + " runs as many times as the loop does, so no range holds it: use `fold` with a clamp, or an i64");
    return t_.error();
  }
  return type;
}

}  // namespace molten
