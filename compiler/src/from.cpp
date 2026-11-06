// `from`: a derived kind, state or recipe written out as its base's members with its own changes made. See from.hpp.
#include "from.hpp"

#include <map>
#include <set>

#include "format.hpp"

namespace molten {

namespace {

TypeRefP clone_type(const TypeRef& t);
StmtP clone_stmt(const Stmt& s);

Block clone_block(const Block& b) {
  Block out;
  for (const StmtP& s : b.stmts) out.stmts.push_back(clone_stmt(*s));
  out.closing = b.closing;
  return out;
}

ExprP maybe(const ExprP& e) { return e ? clone_expr(*e) : nullptr; }

TypeRefP clone_type(const TypeRef& t) {
  auto c = std::make_unique<TypeRef>();
  c->span = t.span;
  c->name = t.name;
  if (t.elem) c->elem = clone_type(*t.elem);
  c->size = t.size;
  c->optional = t.optional;
  c->low = maybe(t.low);
  c->high = maybe(t.high);
  c->step = maybe(t.step);
  c->write = t.write;
  c->exact = t.exact;
  return c;
}

FieldInit clone_field(const FieldInit& f) {
  FieldInit c;
  c.span = f.span;
  c.name = f.name;
  c.value = maybe(f.value);
  return c;
}

Param clone_param(const Param& p) {
  Param c;
  c.span = p.span;
  c.name = p.name;
  if (p.type) c.type = clone_type(*p.type);
  c.is_mut = p.is_mut;
  c.low = maybe(p.low);
  c.high = maybe(p.high);
  c.fallback = maybe(p.fallback);
  return c;
}

StmtP clone_stmt(const Stmt& s) {
  auto c = std::make_unique<Stmt>();
  static_cast<Trivia&>(*c) = static_cast<const Trivia&>(s);
  c->kind = s.kind;
  c->span = s.span;
  c->name = s.name;
  c->a = maybe(s.a);
  c->b = maybe(s.b);
  c->then_block = clone_block(s.then_block);
  c->else_block = clone_block(s.else_block);
  c->has_else = s.has_else;
  c->else_is_if = s.else_is_if;
  for (const FieldInit& f : s.fields) c->fields.push_back(clone_field(f));
  return c;
}

// How tightly an expression binds, as parse_expr.cpp reads it: or 0, and 1, comparison and `in` 2, | 3, xor 4, & 5,
// shifts 6, + - 7, * / 8, ^ 10. Anything that isn't an operator binds tightest.
int binding(const Expr& e) {
  if (e.kind == EK::If) return -1;
  if (e.kind == EK::InRange) return 2;
  if (e.kind != EK::Binary) return 100;
  static const std::map<std::string, int> ops = {{"or", 0}, {"and", 1}, {"==", 2}, {"!=", 2}, {"<", 2}, {">", 2}, {"<=", 2}, {">=", 2}, {"|", 3}, {"xor", 4},
                                                 {"&", 5}, {"<<", 6}, {">>", 6}, {"+", 7}, {"-", 7}, {"*", 8}, {"/", 8}, {"^", 10}};
  auto it = ops.find(e.text);
  return it == ops.end() ? 100 : it->second;
}

ExprP paren(ExprP e) {
  auto p = std::make_unique<Expr>();
  p->kind = EK::Paren;
  p->span = e->span;
  p->kids.push_back(std::move(e));
  return p;
}

// `a OP b` with the brackets a person would have to write, so it parses back as this tree and lowers as the hand copy.
ExprP binary(const std::string& op, int level, ExprP a, ExprP b, const Span& at) {
  if (binding(*a) < level) a = paren(std::move(a));
  if (binding(*b) <= level) b = paren(std::move(b));
  auto e = std::make_unique<Expr>();
  e->kind = EK::Binary;
  e->span = at;
  e->text = op;
  e->kids.push_back(std::move(a));
  e->kids.push_back(std::move(b));
  return e;
}

ExprP clamp_call(ExprP v, ExprP low, ExprP high, const Span& at) {
  auto name = std::make_unique<Expr>();
  name->kind = EK::Name;
  name->span = at;
  name->text = "clamp";
  auto e = std::make_unique<Expr>();
  e->kind = EK::Call;
  e->span = at;
  e->kids.push_back(std::move(name));
  e->kids.push_back(std::move(v));
  e->kids.push_back(std::move(low));
  e->kids.push_back(std::move(high));
  e->arg_names = {"", "", ""};
  e->arg_mut = {false, false, false};
  return e;
}

const char* sort_word(DK k) {
  switch (k) {
    case DK::Key: return "key";
    case DK::In: return "in";
    case DK::Var: return "var";
    case DK::Let: return "let";
    case DK::Art: return "art line";
    case DK::Kind: return "kind";
    case DK::State: return "state";
    case DK::Recipe: return "recipe";
    case DK::Rule: return "rule";
    case DK::On: return "on";
    default: return "member";
  }
}

std::string params_text(const Decl& d) {
  std::string out;
  for (const Param& p : d.params) {
    out += (out.empty() ? "" : ", ") + p.name;
    if (p.type) out += ": " + (p.type->name.empty() ? std::string("[...]") : p.type->name);
  }
  return out;
}

struct Lowering {
  Project& project;
  Diagnostics& diags;
  std::map<const Decl*, Module*> home;
  std::map<const Decl*, int> state;  // 0 new, 1 working, 2 done
  std::vector<const Decl*> stack;
  std::set<std::string> not_numbers;  // Enum and struct type names.

  Decl* find_base(Decl& d) {
    Module* m = home[&d];
    auto in = [&](Module& mod) -> Decl* {
      for (DeclP& x : mod.decls) {
        if (x->name == d.base && x.get() != &d && (x->kind == DK::Kind || x->kind == DK::State || x->kind == DK::Recipe)) return x.get();
      }
      return nullptr;
    };
    if (Decl* x = in(*m)) return x;
    for (DeclP& line : m->decls) {
      if (line->kind != DK::Use) continue;
      for (auto& other : project.modules) {
        if (other->name != line->name || other.get() == m) continue;
        if (Decl* x = in(*other)) return x;
      }
    }
    return nullptr;
  }

  // Whether a field holds a number, as far as its syntax says. A let with no literal is the checker's to say.
  bool numeric(const Decl& f) const {
    if (f.kind == DK::Var || f.kind == DK::In || f.kind == DK::Key) {
      if (!f.type || f.type->elem || f.type->optional) return false;
      const std::string& n = f.type->name;
      return n != "bool" && n != "text" && n != "vec3" && not_numbers.count(n) == 0;
    }
    if (f.kind == DK::Let) return !f.value || (f.value->kind != EK::Bool && f.value->kind != EK::Str && f.value->kind != EK::None);
    return false;
  }

  bool is_bool(const Decl& f) const {
    if (f.kind == DK::Var) return f.type && !f.type->elem && !f.type->optional && f.type->name == "bool";
    if (f.kind == DK::Let) return f.value && f.value->kind == EK::Bool;
    return false;
  }

  // Members as written, with the overrides left out: a block whose `from` couldn't be followed, or that has none.
  void alone(Decl& d) {
    bool any = false;
    for (const DeclP& m : d.members) any = any || m->kind == DK::Override;
    if (!any) return;
    if (d.base.empty()) {
      for (const DeclP& m : d.members) {
        if (m->kind == DK::Override) diags.add(Code::MOL1005, m->span, "`" + m->name + " " + m->how + " ...` changes an inherited value, and " + d.name + " starts from nothing: write `" + sort_word(d.kind) + " " + d.name + " from BASE`, or declare " + m->name + " whole");
      }
    }
    d.written = std::move(d.members);
    d.members.clear();
    d.expanded = true;
    for (const DeclP& m : d.written) {
      if (m->kind == DK::Override) continue;
      DeclP c = clone_decl(*m);
      c->origin_kind = &d;
      d.members.push_back(std::move(c));
    }
  }

  void resolve(Decl& d) {
    int& s = state[&d];
    if (s == 2) return;
    if (d.base.empty()) {
      s = 2;
      alone(d);
      return;
    }
    s = 1;
    stack.push_back(&d);
    Decl* base = find_base(d);
    if (base == nullptr) {
      diags.add(Code::MOL1001, d.base_span, std::string("there's no ") + sort_word(d.kind) + " `" + d.base + "` for " + d.name + " to start from: its module has none, and neither does any it uses");
    } else if (base->kind != d.kind || base->behaviour != d.behaviour) {
      diags.add(Code::MOL1001, d.base_span, "`" + d.base + "` is a " + sort_word(base->kind) + ", and a " + sort_word(d.kind) + " starts from a " + sort_word(d.kind));
      base = nullptr;
    } else if (state[base] == 1) {
      std::string loop = d.name;
      for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
        loop += " from " + (*it)->base;
        if (*it == base) break;
      }
      diags.add(Code::MOL1002, d.base_span, d.name + " goes round to itself, " + loop + ", so it has no first block to start from");
      base = nullptr;
    } else {
      resolve(*base);
    }
    if (base == nullptr) {
      alone(d);
    } else {
      expand(d, *base);
    }
    stack.pop_back();
    s = 2;
  }

  void expand(Decl& d, Decl& base) {
    d.base_decl = &base;
    d.expanded = true;
    d.written = std::move(d.members);
    d.members.clear();
    if (d.kind == DK::Recipe) {
      if (!d.has_params) {
        d.has_params = base.has_params;
        for (const Param& p : base.params) d.params.push_back(clone_param(p));
      } else if (params_text(d) != params_text(base)) {
        diags.add(Code::MOL1004, d.span, "recipe " + d.name + " takes (" + params_text(d) + ") and " + base.name + " takes (" + params_text(base) + "): a recipe from another takes its arguments, so leave them off");
      }
    }
    std::map<std::string, const Decl*> base_by;
    for (const DeclP& m : base.members) {
      const std::string k = member_key(*m);
      if (!k.empty() && base_by.count(k) == 0) base_by[k] = m.get();
    }
    std::map<std::string, Decl*> whole;  // This block's own members by key.
    std::vector<Decl*> lines;            // Its overrides.
    for (const DeclP& w : d.written) {
      if (w->kind == DK::Override) {
        lines.push_back(w.get());
        continue;
      }
      const std::string k = member_key(*w);
      if (k.empty()) continue;
      whole.emplace(k, w.get());
      auto b = base_by.find(k);
      if (b == base_by.end()) continue;
      const Decl& was = *b->second;
      if (was.kind != w->kind) {
        diags.add(Code::MOL1004, w->span, "`" + w->name + "` is " + (was.kind == DK::In || was.kind == DK::Art ? "an " : "a ") + sort_word(was.kind) + " in " + base.name + ", so it's one in " + d.name + " too");
        continue;
      }
      if (was.type && w->type && format_type_key(*was.type) != format_type_key(*w->type)) {
        diags.add(Code::MOL1004, w->type->span, "`" + w->name + "` is " + format_type_key(*was.type) + " in " + base.name + ", so " + d.name + "'s is too: an override changes a value, not its type");
      }
    }
    // Which overrides apply to which field, checked against the base.
    std::map<std::string, std::map<std::string, Decl*>> by_field;
    for (Decl* o : lines) {
      auto b = base_by.find("field:" + o->name);
      if (b == base_by.end()) {
        std::string have;
        for (const auto& [k, m] : base_by) {
          if (k.rfind("field:", 0) == 0 && (m->kind == DK::Var || m->kind == DK::Let || m->kind == DK::Art)) have += (have.empty() ? "" : ", ") + m->name;
        }
        diags.add(Code::MOL1003, o->span, base.name + " has no `" + o->name + "` for " + d.name + " to change" + (have.empty() ? "" : ": it has " + have));
        continue;
      }
      const Decl& f = *b->second;
      auto& hows = by_field[o->name];
      if (hows.count(o->how) != 0) {
        diags.add(Code::MOL1006, o->span, d.name + " already has `" + o->name + " " + o->how + " ...`: one line each to set, add, multiply and clamp");
        continue;
      }
      if (whole.count("field:" + o->name) != 0) {
        diags.add(Code::MOL1006, o->span, d.name + " writes `" + o->name + "` out whole, so there's no inherited value to change: change the whole line");
        continue;
      }
      if (f.kind == DK::Key || f.kind == DK::In) {
        diags.add(Code::MOL1004, o->span, "`" + o->name + "` is " + (f.kind == DK::In ? "an in" : "a key") + " of " + base.name + ": it's set when a row is made, so it has no value here to change");
        continue;
      }
      if (f.kind != DK::Var && f.kind != DK::Let && f.kind != DK::Art) {
        diags.add(Code::MOL1004, o->span, "`" + o->name + "` is a " + sort_word(f.kind) + " of " + base.name + ", and an override changes a var, a let or an art line");
        continue;
      }
      if (o->how != "=" && !numeric(f)) {
        const std::string what = o->how == "+=" ? "adds" : o->how == "*=" ? "multiplies" : "clamps";
        diags.add(Code::MOL1004, o->span, "`" + o->name + "` isn't a number in " + base.name + ", and only a number " + what + ": set it with `" + o->name + " = ...`");
        continue;
      }
      if (o->how == "=" && o->value && f.kind != DK::Art) {
        const EK v = o->value->kind;
        if ((numeric(f) && (v == EK::Bool || v == EK::Str)) || (is_bool(f) && (v == EK::Int || v == EK::Float || v == EK::Str))) {
          diags.add(Code::MOL1004, o->value->span, "`" + o->name + "` is " + (f.type ? format_type_key(*f.type) : std::string(is_bool(f) ? "bool" : "a number")) + " in " + base.name + ", and `" + format_expr(*o->value) + "` isn't one");
          continue;
        }
      }
      hows[o->how] = o;
    }
    // The base's members in its order, each replaced or changed here; then this block's new ones, in its order.
    std::set<const Decl*> used;
    for (const DeclP& m : base.members) {
      const std::string k = member_key(*m);
      auto w = k.empty() ? whole.end() : whole.find(k);
      if (w != whole.end() && used.insert(w->second).second) {
        DeclP c = clone_decl(*w->second);
        c->inherited = m.get();
        c->origin_kind = &d;
        d.members.push_back(std::move(c));
        continue;
      }
      DeclP c = clone_decl(*m);
      c->inherited = m.get();
      c->origin_kind = m->origin_kind != nullptr ? m->origin_kind : &base;
      auto hows = by_field.find(m->name);
      if (k.rfind("field:", 0) == 0 && hows != by_field.end()) {
        for (const char* how : {"=", "+=", "*=", "in"}) {
          auto o = hows->second.find(how);
          if (o == hows->second.end() || !c->value) continue;
          const Decl& line = *o->second;
          if (line.how == "=") c->value = clone_expr(*line.value);
          else if (line.how == "+=") c->value = binary("+", 7, std::move(c->value), clone_expr(*line.value), line.span);
          else if (line.how == "*=") c->value = binary("*", 8, std::move(c->value), clone_expr(*line.value), line.span);
          else c->value = clamp_call(std::move(c->value), clone_expr(*line.value), clone_expr(*line.else_value), line.span);
          c->overrides.push_back(o->second);
          c->origin_kind = &d;
          c->span = line.span;  // Where this value is now written, for the Scene and the table: the override line.
        }
      }
      d.members.push_back(std::move(c));
    }
    for (const DeclP& w : d.written) {
      if (w->kind == DK::Override || used.count(w.get()) != 0) continue;
      DeclP c = clone_decl(*w);
      c->origin_kind = &d;
      d.members.push_back(std::move(c));
    }
  }

  // A type as it reads, for comparing a field's with its base's.
  static std::string format_type_key(const TypeRef& t) { return format_type(t); }
};

}  // namespace

ExprP clone_expr(const Expr& e) {
  auto c = std::make_unique<Expr>();
  c->kind = e.kind;
  c->span = e.span;
  c->text = e.text;
  c->bind = e.bind;
  c->acc = e.acc;
  for (const ExprP& k : e.kids) c->kids.push_back(clone_expr(*k));
  c->arg_names = e.arg_names;
  c->arg_mut = e.arg_mut;
  for (const ExprP& k : e.parts) c->parts.push_back(clone_expr(*k));
  c->word = e.word;
  return c;
}

DeclP clone_decl(const Decl& d) {
  auto c = std::make_unique<Decl>();
  static_cast<Trivia&>(*c) = static_cast<const Trivia&>(d);
  c->kind = d.kind;
  c->span = d.span;
  c->name = d.name;
  c->stub = d.stub;
  c->shader = d.shader;
  c->level = d.level;
  c->has_params = d.has_params;
  for (const Param& p : d.params) c->params.push_back(clone_param(p));
  if (d.type) c->type = clone_type(*d.type);
  if (d.ret) c->ret = clone_type(*d.ret);
  c->value = maybe(d.value);
  c->target = maybe(d.target);
  c->cond = maybe(d.cond);
  c->every = maybe(d.every);
  c->body = clone_block(d.body);
  for (const DeclP& m : d.members) c->members.push_back(clone_decl(*m));
  c->closing = d.closing;
  c->filter = d.filter;
  c->draw_space = d.draw_space;
  c->at = maybe(d.at);
  c->tier = d.tier;
  c->tier_span = d.tier_span;
  c->weight = d.weight;
  c->need = d.need;
  c->weight_span = d.weight_span;
  c->group = d.group;
  c->group_weight = d.group_weight;
  c->group_need = d.group_need;
  c->group_span = d.group_span;
  c->group_trivia = d.group_trivia;
  c->group_closing = d.group_closing;
  c->extent = d.extent;
  c->rank = d.rank;
  c->else_value = maybe(d.else_value);
  c->save = d.save;
  c->label = d.label;
  for (const FieldInit& f : d.fields) c->fields.push_back(clone_field(f));
  c->names = d.names;
  c->keeps = d.keeps;
  c->tabs = d.tabs;
  c->bind = d.bind;
  c->key = maybe(d.key);
  c->off = maybe(d.off);
  c->back = d.back;
  c->cut_none = d.cut_none;
  c->whole = d.whole;
  c->paused = d.paused;
  c->region = d.region;
  c->trigger_name = d.trigger_name;
  c->trigger_folder = d.trigger_folder;
  c->trigger_off = d.trigger_off;
  c->hidden = d.hidden;
  c->behaviour = d.behaviour;
  c->aside = d.aside;
  c->base = d.base;
  c->base_span = d.base_span;
  c->how = d.how;
  c->ui_on = d.ui_on;
  c->ui_anchor = d.ui_anchor;
  c->ui_panel = d.ui_panel;
  c->size_w = d.size_w;
  c->size_h = d.size_h;
  c->count = d.count;
  c->width = maybe(d.width);
  return c;
}

std::string member_key(const Decl& d) {
  switch (d.kind) {
    case DK::Key:
    case DK::In:
    case DK::Var:
    case DK::Let:
    case DK::Art:
      return "field:" + d.name;
    case DK::Rule: return "rule:" + d.name;
    case DK::On: return "on:" + d.name + d.region + d.trigger_name;
    case DK::Action: return "action:" + d.name;
    case DK::Home: return "home:" + d.name;
    case DK::Join: return "join:" + d.name;
    case DK::Wear: return "wear:" + d.name;
    case DK::Part: return "part:" + d.name;
    case DK::Level: return "level:" + d.name;
    case DK::Identity: return "identity";
    case DK::Keep: return "keep";
    case DK::Tier: return "tier";
    case DK::Pause: return "pause";
    default: return "";
  }
}

std::vector<const Decl*> from_chain(const Decl& d) {
  std::vector<const Decl*> out;
  for (const Decl* at = d.base_decl; at != nullptr && out.size() < 64; at = at->base_decl) out.push_back(at);
  return out;
}

void lower_from(Project& project, Diagnostics& diags) {
  if (project.from_lowered) return;
  project.from_lowered = true;
  Lowering l{project, diags, {}, {}, {}, {}};
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->kind == DK::TypeEnum || d->kind == DK::TypeStruct) l.not_numbers.insert(d->name);
      if (d->kind == DK::Kind || d->kind == DK::State || d->kind == DK::Recipe) l.home[d.get()] = m.get();
    }
  }
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->kind == DK::Kind || d->kind == DK::State || d->kind == DK::Recipe) l.resolve(*d);
    }
  }
}

}  // namespace molten
