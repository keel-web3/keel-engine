// Calls: conversions, built-ins, fns, recipes, spaces, stubs, methods and queries.
#include <set>
#include "checker.hpp"
#include "format.hpp"

namespace molten {

namespace {

bool is_builtin_fn(const std::string& name) {
  static const char* const names[] = {"floor", "ceil", "round", "sqrt", "dcos", "dsin", "dtan", "datan", "datan2", "dexp", "dlog", "dlog2", "dlog10", "dpow", "dcbrt", "dasin", "dacos", "dhypot", "div", "rem", "clz", "rotl", "abs", "min", "max", "clamp", "mix", "length", "unit", "wrap", "sin8", "cos8", "code_at", "text_size", "utf16_at", "utf16_size"};
  for (const char* n : names) {
    if (name == n) return true;
  }
  return false;
}

}  // namespace

bool Checker::arg_count(Expr& e, size_t count, const std::string& name) {
  if (e.kids.size() - 1 == count) return true;
  d_.add(Code::MOL0304, e.span, name + " takes " + std::to_string(count) + " argument" + (count == 1 ? "" : "s"));
  return false;
}

void Checker::check_args(Expr& call, std::vector<Param>& params, size_t skip) {
  size_t count = params.size() - skip;
  std::vector<bool> filled(count, false);
  bool named = false;
  for (size_t i = 1; i < call.kids.size(); i += 1) {
    Expr& arg = *call.kids[i];
    const std::string& name = call.arg_names[i - 1];
    size_t slot = i - 1;
    if (name.empty()) {
      if (named) {
        d_.add(Code::MOL0304, arg.span, "positional arguments come before named ones");
        return;
      }
      if (slot >= count) {
        d_.add(Code::MOL0304, arg.span, "too many arguments: this takes " + std::to_string(count));
        return;
      }
    } else {
      named = true;
      slot = count;
      for (size_t k = 0; k < count; k += 1) {
        if (params[k + skip].name == name) slot = k;
      }
      if (slot == count) {
        d_.add(Code::MOL0304, arg.span, "no parameter is named `" + name + "`");
        return;
      }
      if (filled[slot]) {
        d_.add(Code::MOL0304, arg.span, "`" + name + "` is given twice");
        return;
      }
    }
    filled[slot] = true;
    Param& param = params[slot + skip];
    bool marked = call.arg_mut[i - 1];
    if (param.is_mut && !marked) {
      d_.add(Code::MOL0418, arg.span, "`" + param.name + "` is changed by this call: write `mut " + format_expr(arg) + "`");
      settled(arg);
    } else if (!param.is_mut && marked) {
      d_.add(Code::MOL0419, arg.span, "`" + param.name + "` isn't changed by this call, so it takes no `mut`");
      settled(arg);
    } else if (marked) {
      assign(arg, nullptr, arg.span);
      if (arg.type != nullptr) coerce(arg, arg.type, param_type(param));
    } else {
      expect(arg, param_type(param));
    }
  }
  for (size_t k = 0; k < count; k += 1) {
    if (!filled[k]) {
      d_.add(Code::MOL0304, call.span, "missing argument `" + params[k + skip].name + "`");
      return;
    }
  }
}

const Type* Checker::call_decl(Expr& e, Decl& target, size_t skip, Ref ref) {
  e.ref = ref;
  e.decl = &target;
  e.receiver = skip == 1;
  note_read(&target);
  if (skip == 1 && target.params[0].is_mut) {
    d_.add(Code::MOL0418, e.kids[0]->span, "`" + target.params[0].name + "` is changed by this call, so call it as a fn with `mut` on that argument");
  }
  check_args(e, target.params, skip);
  if (target.kind == DK::Recipe) return t_.of_decl(TK::Recipe, &target);
  if (target.kind == DK::Space) return t_.of_decl(TK::Space, &target);
  if (target.ret) return resolve(*target.ret);
  return t_.void_type();
}

const Type* Checker::call_builtin(Expr& e, const std::string& name, const Type* want) {
  e.ref = Ref::Builtin;
  e.text = name;
  const Type* number_want = want != nullptr && is_float(want) ? want : nullptr;
  auto real = [&](Expr& arg, const Type* pass) {
    const Type* type = check(arg, pass);
    if (type->kind == TK::Error) return type;
    if (!is_float(type) && type->kind != TK::IntLit) {
      d_.add(Code::MOL0301, arg.span, name + " needs a real number, and this is " + type->name);
      return t_.error();
    }
    return type;
  };
  if (name == "text_size") {
    if (!arg_count(e, 1, name)) return t_.error();
    expect(*e.kids[1], t_.text());
    return t_.i32();
  }
  if (name == "utf16_size") {
    if (!arg_count(e, 1, name)) return t_.error();
    expect(*e.kids[1], t_.text());
    return t_.i32();
  }
  if (name == "code_at" || name == "utf16_at") {
    if (!arg_count(e, 2, name)) return t_.error();
    expect(*e.kids[1], t_.text());
    expect(*e.kids[2], t_.i32());
    return t_.i32();
  }
  if (name == "dcos" || name == "dsin" || name == "dtan" || name == "datan" || name == "dexp" || name == "dlog" || name == "dlog2" || name == "dlog10" || name == "dcbrt" || name == "dasin" || name == "dacos") {
    if (!arg_count(e, 1, name)) return t_.error();
    expect(*e.kids[1], t_.f64());
    return t_.f64();
  }
  if (name == "datan2" || name == "dpow" || name == "dhypot") {
    if (name == "dhypot" && e.kids.size() == 4) {
      for (size_t i = 1; i < 4; i += 1) expect(*e.kids[i], t_.f64());
      return t_.f64();
    }
    if (!arg_count(e, 2, name)) return t_.error();
    expect(*e.kids[1], t_.f64());
    expect(*e.kids[2], t_.f64());
    return t_.f64();
  }
  if (name == "clz" || name == "rotl") {
    if (!arg_count(e, name == "clz" ? 1 : 2, name)) return t_.error();
    const Type* a = check(*e.kids[1]);
    if (a->kind == TK::Error) return t_.error();
    if (is_flex(a)) {
      default_type(*e.kids[1]);
      a = e.kids[1]->type;
    }
    if (!is_int(a) || a->ranged || a->frac > 0) {
      d_.add(a->frac > 0 ? Code::MOL0325 : Code::MOL0301, e.kids[1]->span, name + " counts bits, so it needs a machine integer, not " + a->name + ": convert it first");
      return t_.error();
    }
    if (name == "clz") return t_.i32();
    const Type* n = check(*e.kids[2]);
    if (n->kind == TK::Error) return t_.error();
    if (is_flex(n)) default_type(*e.kids[2]);
    if (!is_int(e.kids[2]->type) || e.kids[2]->type->frac > 0) {
      d_.add(Code::MOL0301, e.kids[2]->span, "rotl turns by a whole number of bits");
      return t_.error();
    }
    return a;
  }
  if (name == "floor" || name == "ceil" || name == "sqrt") {
    if (!arg_count(e, 1, name)) return t_.error();
    const Type* type = real(*e.kids[1], number_want);
    if (is_flex(type)) {
      settle(*e.kids[1], t_.num());
      return t_.num();
    }
    return type;
  }
  if (name == "sin8" || name == "cos8") {
    if (!arg_count(e, 1, name)) return t_.error();
    const Type* u8 = t_.builtin("u8");
    expect(*e.kids[1], u8);
    return t_.builtin("q8");
  }
  if (name == "round") {
    if (!arg_count(e, 1, name)) return t_.error();
    const Type* type = real(*e.kids[1], nullptr);
    if (type->kind == TK::Error) return type;
    default_type(*e.kids[1]);
    return t_.int_lit();
  }
  if (name == "abs") {
    if (!arg_count(e, 1, name)) return t_.error();
    const Type* type = check(*e.kids[1], want);
    if (type->kind != TK::Error && !is_numeric(type)) {
      d_.add(Code::MOL0301, e.kids[1]->span, "abs needs a number");
      return t_.error();
    }
    return type;
  }
  if (name == "min" || name == "max") {
    if (!arg_count(e, 2, name)) return t_.error();
    const Type* pass = want != nullptr && is_numeric(want) ? want : nullptr;
    const Type* a = check(*e.kids[1], pass);
    const Type* b = check(*e.kids[2], is_flex(a) || !is_numeric(a) ? pass : a);
    if (a->kind == TK::Error || b->kind == TK::Error) return t_.error();
    if (!is_numeric(a) || !is_numeric(b)) {
      d_.add(Code::MOL0301, e.span, name + " needs numbers");
      return t_.error();
    }
    return join_numbers(*e.kids[1], *e.kids[2], e.span, want);
  }
  if (name == "clamp") {
    if (!arg_count(e, 3, name)) return t_.error();
    const Type* pass = want != nullptr && is_numeric(want) ? want : nullptr;
    const Type* a = check(*e.kids[1], pass);
    const Type* low = check(*e.kids[2], is_flex(a) || !is_numeric(a) ? pass : a);
    const Type* high = check(*e.kids[3], is_flex(a) || !is_numeric(a) ? pass : a);
    if (a->kind == TK::Error || low->kind == TK::Error || high->kind == TK::Error) return t_.error();
    if (!is_numeric(a) || !is_numeric(low) || !is_numeric(high)) {
      d_.add(Code::MOL0301, e.span, "clamp needs numbers");
      return t_.error();
    }
    const Type* joined = join_numbers(*e.kids[1], *e.kids[2], e.span, want);
    if (joined->kind == TK::Error) return joined;
    joined = join_numbers(*e.kids[1], *e.kids[3], e.span, want);
    if (joined->kind == TK::Error) return joined;
    if (!is_flex(joined)) {
      if (is_flex(e.kids[2]->type)) settle(*e.kids[2], joined);
      if (is_flex(e.kids[1]->type)) settle(*e.kids[1], joined);
    }
    return joined;
  }
  if (name == "mix") {
    if (!arg_count(e, 3, name)) return t_.error();
    const Type* pass = number_want;
    const Type* a = real(*e.kids[1], pass);
    const Type* b = real(*e.kids[2], is_flex(a) ? pass : a);
    const Type* c = real(*e.kids[3], is_flex(a) ? pass : a);
    if (a->kind == TK::Error || b->kind == TK::Error || c->kind == TK::Error) return t_.error();
    const Type* joined = join_numbers(*e.kids[1], *e.kids[2], e.span, want);
    if (joined->kind == TK::Error) return joined;
    if (is_flex(joined)) {
      joined = number_want != nullptr ? number_want : t_.num();
      settle(*e.kids[1], joined);
      settle(*e.kids[2], joined);
    }
    if (is_flex(c)) {
      settle(*e.kids[3], joined);
    } else if (!widens_to(c, joined) && !widens_to(joined, c)) {
      d_.add(Code::MOL0302, e.kids[3]->span, c->name + " and " + joined->name + " don't mix");
    }
    return joined;
  }
  if (name == "length" || name == "unit") {
    if (!arg_count(e, 1, name)) return t_.error();
    expect(*e.kids[1], t_.vec3());
    return name == "length" ? t_.num() : t_.vec3();
  }
  // wrap(value, count) keeps an integer inside 0..count. div and rem take the same two.
  if (!arg_count(e, 2, name)) return t_.error();
  const Type* a = check(*e.kids[1]);
  const Type* b = check(*e.kids[2], is_flex(a) ? nullptr : a);
  if (a->kind == TK::Error || b->kind == TK::Error) return t_.error();
  if (!is_int(a) || !is_int(b)) {
    d_.add(Code::MOL0301, e.span, name + " needs integers");
    return t_.error();
  }
  if (name != "wrap" && (a->frac > 0 || b->frac > 0)) {
    d_.add(Code::MOL0325, e.span, name + " is for whole numbers: convert with `bits`, or use `/`");
    return t_.error();
  }
  const Type* joined = join_numbers(*e.kids[1], *e.kids[2], e.span, want);
  if (count_is_zero(*e.kids[2])) {
    d_.add(Code::MOL0324, e.kids[2]->span, e.kids[2]->type != nullptr && e.kids[2]->type->ranged ? "this count can be 0: use a range that leaves it out" : "this count is 0, and the answer would be 0 on every target");
  }
  return joined;
}

const Type* Checker::call_query(Expr& e, const Type* base, const std::string& method) {
  Decl* face = base->decl;
  e.ref = Ref::Method;
  // `near` and `get` read the whole face, each lowering as one call on it.
  if (method == "near" || method == "get") {
    const Expr& on = *e.kids[0]->kids[0];
    if (on.kind != EK::Name || on.ref != Ref::Face) {
      const std::string& name = face->name;
      d_.add(Code::MOL0433, e.kids[0]->span, method == "near" ? "near runs on a face itself: put it first, as `" + name + ".near(at, radius).where(...)`" : "get runs on a face itself: `" + name + ".get(key)`, then test the row");
      return t_.error();
    }
  }
  if (method == "near") {
    if (!arg_count(e, 2, "near")) return t_.error();
    expect(*e.kids[1], t_.vec3());
    expect(*e.kids[2], t_.num());
    return base;
  }
  if (method == "where") {
    if (!arg_count(e, 1, "where")) return t_.error();
    Decl* saved = c_.row_face;
    c_.row_face = face;
    condition(*e.kids[1]);
    c_.row_face = saved;
    return base;
  }
  if (method == "get") {
    if (!arg_count(e, 1, "get")) return t_.error();
    // The key is the joining kind's own, as it or as an optional, so every lowering compares like with like.
    Decl* key = face_key(*face);
    if (key == nullptr) {
      d_.add(Code::MOL0431, e.span, "get finds a row by its key, and no kind that joins " + face->name + " has one: give it `key id: u32`, or use `first`");
      return t_.error();
    }
    const Type* type = decl_type(*key);
    if (type->kind == TK::Error) return type;
    expect(*e.kids[1], t_.optional(type));
    return t_.optional(t_.of_decl(TK::Row, face));
  }
  if (method == "first") {
    if (!arg_count(e, 1, "first")) return t_.error();
    Expr& arg = *e.kids[1];
    if (arg.kind != EK::Arrow) {
      d_.add(Code::MOL0304, arg.span, "first takes a test, such as `s => s.team == 1`");
      return t_.error();
    }
    push_scope();
    declare_local(arg.bind, t_.of_decl(TK::Row, face), false, arg.span);
    condition(*arg.kids[0]);
    pop_scope();
    arg.type = t_.void_type();
    return t_.optional(t_.of_decl(TK::Row, face));
  }
  if (method == "closest") {
    if (!arg_count(e, 1, "closest")) return t_.error();
    Expr& arg = *e.kids[1];
    if (arg.kind != EK::Arrow) {
      d_.add(Code::MOL0304, arg.span, "closest takes a number, such as `s => length(s.at - at)`");
      return t_.error();
    }
    push_scope();
    declare_local(arg.bind, t_.of_decl(TK::Row, face), false, arg.span);
    settled(*arg.kids[0]);
    pop_scope();
    arg.type = t_.void_type();
    return t_.optional(t_.of_decl(TK::Row, face));
  }
  d_.add(Code::MOL0206, e.span, "a query has near, where, first, closest, get and count");
  return t_.error();
}

// A fn in the module that declares a type, taking that type first, reads as value.fn(...).
Decl* Checker::type_fn(const Type& type, const std::string& method, const Span& span) {
  if (type.kind != TK::Struct || decl_home_.count(type.decl) == 0) return nullptr;
  Module* home = decl_home_[type.decl];
  auto it = module_names_.find(home->short_name + "." + method);
  if (it == module_names_.end() || it->second->kind != DK::Fn || it->second->params.empty()) return nullptr;
  if (param_type(it->second->params[0]) != &type) return nullptr;
  if (home != c_.module && used_module(home->short_name) == nullptr) {
    d_.add(Code::MOL0204, span, "add `use` for module `" + home->short_name + "`");
    return nullptr;
  }
  return it->second;
}

// A type's name called with its fields builds one: Vec3(x, y, z), Flight(at: a, ...).
const Type* Checker::build_value(Expr& e, const std::string& name) {
  e.ref = Ref::Build;
  if (name == "Vec3") {
    if (!arg_count(e, 3, name)) return t_.error();
    for (size_t i = 1; i < e.kids.size(); i += 1) expect(*e.kids[i], t_.f64());
    return t_.vec3();
  }
  Decl& type = *named(types_, name, e.span);
  if (type.params.empty()) {
    for (DeclP& field : type.members) {
      Param p;
      p.span = field->span;
      p.name = field->name;
      p.resolved = decl_type(*field);
      type.params.push_back(std::move(p));
    }
  }
  e.decl = &type;
  check_args(e, type.params, 0);
  return t_.of_decl(TK::Struct, &type);
}

const Type* Checker::call_field(Expr& e) {
  Expr& callee = *e.kids[0];
  Expr& base = *callee.kids[0];
  const std::string& method = callee.text;
  // A stub const and a stub namespace can share a word, such as `trees` and `trees.of`.
  bool stub_value_namespace = base.kind == EK::Name && stub_consts_.count(base.text) != 0 && stub_fn(base.text + "." + method, e.span) != nullptr;
  if (base.kind == EK::Name && (stub_value_namespace || !bound_value(base.text))) {
    if (banned_use(base.text, base.span, false) || banned_use(method, callee.span, true)) return t_.error();
    std::string full = base.text + "." + method;
    if (Decl* stub = stub_fn(full, e.span)) return call_decl(e, *stub, 0, Ref::Stub);
    if (modules_.count(base.text) != 0) {
      if (used_module(base.text) == nullptr) {
        d_.add(Code::MOL0204, base.span, "add `use` for module `" + base.text + "`");
        return t_.error();
      }
      auto it = module_names_.find(full);
      if (it != module_names_.end() && it->second->kind == DK::Fn) return call_decl(e, *it->second, 0, Ref::Fn);
    }
    d_.add(Code::MOL0201, callee.span, "`" + full + "` isn't declared");
    return t_.error();
  }
  const Type* type = check(base);
  if (type->kind == TK::Error) return type;
  if (banned_use(method, callee.span, true)) return t_.error();
  if (type->kind == TK::Optional) {
    d_.add(Code::MOL0306, base.span, "`" + format_expr(base) + "` may be none");
    return t_.error();
  }
  if (type->kind == TK::Query) return call_query(e, type, method);
  if (Decl* stub = stub_fn(type->name + "." + method, e.span)) return call_decl(e, *stub, 1, Ref::Stub);
  if (Decl* fn = type_fn(*type, method, base.span); fn != nullptr) return call_decl(e, *fn, 1, Ref::Fn);
  d_.add(Code::MOL0201, callee.span, type->name + " has no fn `" + method + "`");
  return t_.error();
}

const Type* Checker::check_call(Expr& e, const Type* want) {
  Expr& callee = *e.kids[0];
  if (callee.kind == EK::Field) return call_field(e);
  if (callee.kind != EK::Name) {
    d_.add(Code::MOL0314, callee.span, "only a name can be called");
    return t_.error();
  }
  const std::string& name = callee.text;
  static const std::set<std::string> gpu_only = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "pow", "exp", "exp2", "log", "log2", "sqrt", "inversesqrt", "dFdx", "dFdy", "fwidth", "texture", "textureLod", "textureGrad", "noise"};
  if (c_.piece != nullptr && c_.piece->shader && gpu_only.count(name) != 0) {
    d_.add(Code::MOL0510, callee.span, "`" + name + "` differs between GPUs: use an exact one of your own, or a table");
    return t_.error();
  }
  if (name == "now") {
    d_.add(Code::MOL0314, callee.span, "`now` is a value: read it as `now`, with no ()");
    return t_.error();
  }
  // `entropy()`: 32 random bits from the machine, unseeded, as a u32 like a hash. Only where the game isn't deterministic.
  if (name == "entropy") {
    if (!arg_count(e, 0, name)) return t_.error();
    if (live_read(false, callee.span)) return t_.error();
    e.ref = Ref::Builtin;
    e.text = name;
    return t_.builtin("u32");
  }
  if (banned_use(name, callee.span, false)) return t_.error();
  for (const Local& l : c_.locals) {
    if (l.name == name) {
      d_.add(Code::MOL0314, callee.span, "`" + name + "` is a value");
      return t_.error();
    }
  }
  if (const Type* cast = t_.builtin(name); cast != nullptr && is_numeric(cast)) return check_cast(e, cast);
  if (name == "Vec3") return build_value(e, name);
  if (Decl* type = named(types_, name, e.span); type != nullptr && type->kind == DK::TypeStruct && !type->members.empty()) return build_value(e, name);
  if (Decl* m = find_member(name); m != nullptr && m->kind == DK::Action) return call_decl(e, *m, 0, Ref::Action);
  if (c_.module != nullptr) {
    auto it = module_names_.find(c_.module->short_name + "." + name);
    if (it != module_names_.end() && it->second->kind == DK::Fn) return call_decl(e, *it->second, 0, Ref::Fn);
    if (it != module_names_.end()) {
      d_.add(Code::MOL0314, callee.span, "`" + name + "` is a const");
      return t_.error();
    }
  }
  if (Decl* recipe = named(recipes_, name, e.span)) return call_decl(e, *recipe, 0, Ref::Recipe);
  if (Decl* space = named(spaces_, name, e.span)) return call_decl(e, *space, 0, Ref::Space);
  if (Decl* stub = stub_fn(name, e.span)) return call_decl(e, *stub, 0, Ref::Stub);
  if (is_builtin_fn(name)) return call_builtin(e, name, want);
  d_.add(Code::MOL0201, callee.span, "`" + name + "` isn't declared");
  return t_.error();
}

}  // namespace molten
