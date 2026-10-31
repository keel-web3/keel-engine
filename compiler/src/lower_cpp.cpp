#include "lower_cpp.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "format.hpp"
#include "types.hpp"

namespace molten {

namespace {

// C++ operator binding, tighter is higher.
enum Prec { kTernary = 3, kOr = 4, kAnd = 5, kBitOr = 6, kBitXor = 7, kBitAnd = 8, kEq = 9, kCompare = 10, kShift = 11, kAdd = 12, kMul = 13, kUnary = 15, kPrimary = 16 };

struct Unsupported {
  std::string reason;
};

std::string cpp_name(const std::string& name, bool in_rule) {
  static const std::set<std::string> taken = {
      "auto", "bool", "char", "class", "const", "default", "delete", "do", "double", "enum", "explicit", "extern", "float", "friend", "goto", "inline", "int", "long",
      "mutable", "namespace", "new", "operator", "private", "protected", "public", "register", "short", "signed", "sizeof", "static", "struct", "template", "this",
      "typedef", "typeid", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "while", "try", "catch", "throw", "switch", "case", "break", "continue"};
  if (taken.count(name) != 0 || (in_rule && (name == "t" || name == "r"))) return name + "_";
  return name;
}

std::string namespace_of(const std::string& module) {
  std::string out;
  for (char c : module) {
    if (c == '.') {
      out += "::";
    } else {
      out += c;
    }
  }
  return out;
}

std::string wrap_if(bool needed, const std::string& text) { return needed ? "(" + text + ")" : text; }

class Lowering {
 public:
  Lowering(const Project& project, Module& module) : project_(project), module_(module) {
    for (const auto& m : project.modules) {
      for (const DeclP& d : m->decls) home_[d.get()] = m.get();
    }
  }

  LoweredCpp run() {
    std::string source = base_name(project_.files[module_.file].path);
    source_ = source;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Const) piece_const(*d);
      if (d->kind == DK::Fn) piece_fn(*d);
      if (d->kind == DK::Kind) piece_kind(*d);
      if (d->kind == DK::Always) skip(d->span, "always " + format_expr(*d->value), "always lines are tested, and that test isn't built yet");
      if (d->kind == DK::Vector) skip(d->span, "vector " + d->name, "vectors aren't checked by build yet");
      if (d->kind == DK::Space) skip(d->span, "space " + d->name, "spaces need the engine's cell and streaming calls");
      if (d->kind == DK::Recipe) skip(d->span, "recipe " + d->name, "recipes need the engine's art calls");
      if (d->kind == DK::Event) skip(d->span, "event " + d->name, "events have no queue in C++ yet");
      if (d->kind == DK::Face) skip(d->span, "face " + d->name, "faces have no C++ yet");
      if (d->kind == DK::State) skip(d->span, "state " + d->name, "states have no C++ yet");
      if (d->kind == DK::Screen) skip(d->span, "screen " + d->name, "screens have no C++ yet");
      if (d->kind == DK::Target) skip(d->span, "target " + d->name, "this build has no cut for that target");
    }
    LoweredCpp out;
    out.header = header(source);
    out.skipped = skipped_;
    return out;
  }

 private:
  void skip(const Span& span, const std::string& piece, const std::string& reason) { skipped_.push_back({span, piece, reason}); }

  std::string pad(int depth) const { return std::string(static_cast<size_t>(depth) * 2, ' '); }

  // --- Types ---

  std::string decl_type_name(const Decl& d) {
    auto it = home_.find(&d);
    if (it == home_.end()) throw Unsupported{"type `" + d.name + "` isn't top level"};
    Module* home = it->second;
    return home == &module_ ? d.name : namespace_of(home->name) + "::" + d.name;
  }

  void need_type(Decl& d) {
    if (d.members.empty() && d.kind == DK::TypeStruct) throw Unsupported{"`" + d.name + "` is a stub with no fields"};
    if (std::find(needed_types_.begin(), needed_types_.end(), &d) != needed_types_.end()) return;
    for (DeclP& f : d.members) {
      if (f->vtype != nullptr) cpp_type(f->vtype);
    }
    needed_types_.push_back(&d);
  }

  std::string cpp_type(const Type* t) {
    switch (t->kind) {
      case TK::Bool: return "bool";
      case TK::Int: return (t->is_signed ? "int" : "uint") + std::to_string(t->bits) + "_t";
      case TK::Float: return t->rank == 1 ? "float" : "double";
      case TK::Vec3: return "mol::Vec3";
      case TK::Struct:
      case TK::Enum:
        if (t->decl->kind != DK::TypeStruct && t->decl->kind != DK::TypeEnum) throw Unsupported{"`" + t->name + "` has no C++ type yet"};
        need_type(*t->decl);
        return decl_type_name(*t->decl);
      case TK::Optional: return "std::optional<" + cpp_type(t->elem) + ">";
      case TK::Array: return "std::array<" + cpp_type(t->elem) + ", " + std::to_string(t->size) + ">";
      default:
        throw Unsupported{"`" + t->name + "` has no C++ type yet"};
    }
  }

  std::string param_decl(const Type* t, const std::string& name) {
    std::string type = cpp_type(t);
    if (t->kind == TK::Struct || t->kind == TK::Optional || t->kind == TK::Array) return "const " + type + "& " + name;
    return type + " " + name;
  }

  // --- Expressions ---

  std::string literal(const Expr& e) {
    const Type* t = e.type;
    if (t == nullptr) throw Unsupported{"an untyped literal"};
    if (t->kind == TK::Float) {
      std::string text = e.text;
      if (e.kind == EK::Int && text.rfind("0x", 0) == 0) text = std::to_string(std::stoull(text, nullptr, 16));
      if (text.find('.') == std::string::npos && text.find('e') == std::string::npos && text.find('E') == std::string::npos) text += ".0";
      return t->rank == 1 ? text + "f" : text;
    }
    if (t->kind != TK::Int) throw Unsupported{"a literal of type " + t->name};
    if (t->bits == 32) return t->is_signed ? e.text : e.text + "u";
    return cpp_type(t) + "(" + e.text + ")";
  }

  // `e` as a value of `want`, adding a conversion where its own type differs.
  std::string as(const Expr& e, const Type* want, int parent) {
    if (e.type == want || want == nullptr || !is_numeric(want) || !is_numeric(e.type)) return expr(e, parent);
    return cpp_type(want) + "(" + expr(e, 0) + ")";
  }

  std::string test(const Expr& e, int parent) {
    if (e.type != nullptr && e.type->kind == TK::Optional) return expr(e, kPrimary) + ".has_value()";
    return expr(e, parent);
  }

  std::string name_expr(const Expr& e) {
    switch (e.ref) {
      case Ref::Local:
      case Ref::Param:
        return cpp_name(e.text, in_rule_);
      case Ref::Const:
        if (e.decl == nullptr || home_[e.decl] != &module_) throw Unsupported{"reads `" + e.text + "` from another module"};
        return cpp_name(e.text, false);
      case Ref::Enum:
        cpp_type(e.type);
        return decl_type_name(*e.type->decl) + "::" + e.text;
      case Ref::Member:
        return member_read(e);
      case Ref::Builtin:
        if (e.text == "TICK") return is_int(e.type) ? cpp_type(e.type) + "(mol::TICK)" : "mol::TICK";
        if (e.text == "inf") return "mol::inf";
        if (e.text == "tick") {
          uses_tick_ = true;
          return e.type->kind == TK::Int && e.type->bits == 64 && e.type->is_signed ? "tick" : cpp_type(e.type) + "(tick)";
        }
        throw Unsupported{"`" + e.text + "` has no C++ yet"};
      default:
        throw Unsupported{"`" + e.text + "` has no C++ yet"};
    }
  }

  std::string column(const std::string& name, const Type* type) {
    if (!in_rule_) throw Unsupported{"a row field outside a rule"};
    std::string cpp = cpp_type(type);
    if (std::find_if(rule_columns_.begin(), rule_columns_.end(), [&](const auto& c) { return c.first == name; }) == rule_columns_.end()) {
      rule_columns_.emplace_back(name, cpp);
    }
    return "t." + name + "[r]";
  }

  std::string member_read(const Expr& e) {
    Decl* m = e.decl;
    if (m == nullptr) throw Unsupported{"a query column"};
    switch (m->kind) {
      case DK::Var:
      case DK::In:
      case DK::Key:
        return column(cpp_name(e.text, false), m->vtype);
      case DK::Let:
        throw Unsupported{"reads let `" + e.text + "`, and lets aren't lowered yet"};
      default:
        throw Unsupported{"reads `" + e.text + "` whole"};
    }
  }

  // design.shield.capacity is fixed at spawn, so it's a flat column: design_shield_capacity.
  bool art_path(const Expr& e, std::string& out) {
    if (e.kind == EK::Name) {
      if (e.ref == Ref::Member && e.decl != nullptr && e.decl->kind == DK::Art) {
        out = e.text;
        return true;
      }
      return false;
    }
    if (e.kind != EK::Field || !art_path(*e.kids[0], out)) return false;
    out += "_" + e.text;
    return true;
  }

  std::string call_args(const Expr& e) {
    const std::vector<Param>& params = e.decl->params;
    std::vector<std::string> args(params.size());
    for (size_t i = 1; i < e.kids.size(); i += 1) {
      size_t slot = i - 1;
      const std::string& named = e.arg_names[i - 1];
      if (!named.empty()) {
        for (size_t k = 0; k < params.size(); k += 1) {
          if (params[k].name == named) slot = k;
        }
      }
      args[slot] = as(*e.kids[i], params[slot].resolved, 0);
    }
    std::string out;
    for (size_t i = 0; i < args.size(); i += 1) out += (i > 0 ? ", " : "") + args[i];
    return out;
  }

  std::string call_expr(const Expr& e) {
    switch (e.ref) {
      case Ref::Cast: {
        const Expr& x = *e.kids[1];
        std::string type = cpp_type(e.type);
        if (is_float(x.type) && is_int(e.type)) return "mol::to_int<" + type + ">(" + as(x, project_.types->f64(), 0) + ")";
        return type + "(" + expr(x, 0) + ")";
      }
      case Ref::Fn:
        if (e.decl == nullptr || home_[e.decl] != &module_) throw Unsupported{"calls `" + format_expr(*e.kids[0]) + "` from another module"};
        return cpp_name(e.kids[0]->text, false) + "(" + call_args(e) + ")";
      case Ref::Stub: {
        if (e.decl->name.find('.') != std::string::npos) throw Unsupported{"calls the stub `" + e.decl->name + "`"};
        for (const Param& p : e.decl->params) {
          if (p.resolved != nullptr) cpp_type(p.resolved);
        }
        need_stub(*e.decl);
        return decl_stub_name(*e.decl) + "(" + call_args(e) + ")";
      }
      case Ref::Builtin:
        return builtin(e);
      default:
        throw Unsupported{"`" + format_expr(*e.kids[0]) + "` has no C++ yet"};
    }
  }

  std::string decl_stub_name(const Decl& d) { return namespace_of(home_[&d]->name) + "::" + d.name; }

  void need_stub(Decl& d) {
    cpp_type(d.vtype);
    if (std::find(needed_stubs_.begin(), needed_stubs_.end(), &d) == needed_stubs_.end()) needed_stubs_.push_back(&d);
  }

  std::string builtin(const Expr& e) {
    const std::string& name = e.text;
    const Type* t = e.type;
    if (name == "round") {
      std::string inner = "mol::round(" + as(*e.kids[1], project_.types->f64(), 0) + ")";
      return is_int(t) ? "mol::to_int<" + cpp_type(t) + ">(" + inner + ")" : cpp_type(t) + "(" + inner + ")";
    }
    if (name == "min" || name == "max" || name == "wrap" || name == "mix") {
      std::string out = "mol::" + name + "(";
      for (size_t i = 1; i < e.kids.size(); i += 1) out += (i > 1 ? ", " : "") + as(*e.kids[i], t, 0);
      return out + ")";
    }
    return "mol::" + name + "(" + expr(*e.kids[1], 0) + ")";
  }

  std::string fold(const Expr& e, const std::string& seed) {
    std::string acc = fold_depth_ == 0 ? "total_" : "total_" + std::to_string(fold_depth_) + "_";
    std::string type = cpp_type(e.type);
    std::string index_type = cpp_type(e.kids[0]->type);
    std::string start = seed;
    if (start.empty()) start = e.text == "sum" ? cpp_zero(e.type, "0") : cpp_zero(e.type, "1");
    std::string var = cpp_name(e.bind, in_rule_);
    fold_depth_ += 1;
    int inner_indent = indent_ + 1;
    int saved = indent_;
    indent_ = inner_indent + 1;
    std::string body = as(*e.kids[2], e.type, 0);
    indent_ = saved;
    fold_depth_ -= 1;
    std::string step;
    bool wrapping = e.type->kind == TK::Int && e.type->is_signed;
    if (wrapping) {
      step = acc + " = mol::" + (e.text == "sum" ? "add" : "mul") + "(" + acc + ", " + body + ");";
    } else {
      step = acc + (e.text == "sum" ? " += " : " *= ") + body + ";";
    }
    std::string out = global_ ? "[] {\n" : "[&] {\n";
    out += pad(inner_indent) + type + " " + acc + " = " + start + ";\n";
    out += pad(inner_indent) + "for (" + index_type + " " + var + " = " + expr(*e.kids[0], 0) + "; " + var + " < " + expr(*e.kids[1], kCompare + 1) + "; " + var + " += 1) {\n";
    out += pad(inner_indent + 1) + step + "\n";
    out += pad(inner_indent) + "}\n";
    out += pad(inner_indent) + "return " + acc + ";\n";
    out += pad(indent_) + "}()";
    return out;
  }

  std::string cpp_zero(const Type* t, const std::string& digit) {
    if (t->kind == TK::Float) return t->rank == 1 ? digit + ".0f" : digit + ".0";
    return cpp_type(t) + "(" + digit + ")";
  }

  std::string binary(const Expr& e, int parent) {
    const std::string& op = e.text;
    const Expr& l = *e.kids[0];
    const Expr& r = *e.kids[1];
    const Type* t = e.type;
    if (op == "and") return wrap_if(kAnd < parent, test(l, kAnd) + " && " + test(r, kAnd + 1));
    if (op == "or") return wrap_if(kOr < parent, test(l, kOr) + " || " + test(r, kOr + 1));
    if (op == "==" || op == "!=") {
      if (r.kind == EK::None) return wrap_if(op == "==" && kUnary < parent, (op == "==" ? "!" : "") + expr(l, kPrimary) + ".has_value()");
      const Type* shared = wider(l.type, r.type);
      return wrap_if(kEq < parent, as(l, shared, kEq) + " " + op + " " + as(r, shared, kEq + 1));
    }
    if (op == "<" || op == "<=" || op == ">" || op == ">=") {
      const Type* shared = wider(l.type, r.type);
      return wrap_if(kCompare < parent, as(l, shared, kCompare) + " " + op + " " + as(r, shared, kCompare + 1));
    }
    if (op == "^") return "mol::pow(" + as(l, t, 0) + ", " + as(r, project_.types->i32(), 0) + ")";
    if (op == "&" || op == "|" || op == "xor") {
      int prec = op == "&" ? kBitAnd : op == "|" ? kBitOr : kBitXor;
      std::string sym = op == "xor" ? "^" : op;
      std::string text = as(l, t, prec) + " " + sym + " " + as(r, t, prec + 1);
      if (t->bits < 32) return cpp_type(t) + "(" + text + ")";
      return wrap_if(prec < parent, text);
    }
    if (op == "<<" || op == ">>") {
      if (r.kind == EK::Int && t->bits >= 32) {
        bool safe_left = op == ">>" || !t->is_signed;
        if (safe_left) return wrap_if(kShift < parent, expr(l, kShift) + " " + op + " " + as(r, project_.types->i32(), kShift + 1));
      }
      return std::string(op == "<<" ? "mol::shl(" : "mol::shr(") + as(l, t, 0) + ", " + as(r, project_.types->i32(), 0) + ")";
    }
    // + - * /
    if (t->kind == TK::Vec3) {
      int prec = op == "+" || op == "-" ? kAdd : kMul;
      return wrap_if(prec < parent, expr(l, prec) + " " + op + " " + expr(r, prec + 1));
    }
    // a * product(...) and a + sum(...) are chains: a * e0 * e1 ..., left to right.
    if (r.kind == EK::Fold && ((op == "*" && r.text == "product") || (op == "+" && r.text == "sum"))) {
      return fold(r, as(l, r.type, 0));
    }
    if (op == "/" && (is_int(l.type) || is_int(r.type))) {
      return wrap_if(kMul < parent, cpp_type(t) + "(" + expr(l, 0) + ") / " + cpp_type(t) + "(" + expr(r, 0) + ")");
    }
    if (t->kind == TK::Int && t->is_signed) {
      const char* fn = op == "+" ? "add" : op == "-" ? "sub" : "mul";
      return std::string("mol::") + fn + "(" + as(l, t, 0) + ", " + as(r, t, 0) + ")";
    }
    int prec = op == "+" || op == "-" ? kAdd : kMul;
    std::string text = as(l, t, prec) + " " + op + " " + as(r, t, prec + 1);
    if (t->kind == TK::Int && t->bits < 32) return cpp_type(t) + "(" + text + ")";
    return wrap_if(prec < parent, text);
  }

  const Type* wider(const Type* a, const Type* b) {
    if (!is_numeric(a) || !is_numeric(b)) return nullptr;
    return widens_to(a, b) ? b : a;
  }

  std::string expr(const Expr& e, int parent) {
    std::string text = expr_plain(e, parent);
    if (e.unwrap) return wrap_if(kUnary < parent, "*" + text);
    return text;
  }

  std::string expr_plain(const Expr& e, int parent) {
    switch (e.kind) {
      case EK::Int:
      case EK::Float:
        return literal(e);
      case EK::Bool:
        return e.text;
      case EK::Name:
        return name_expr(e);
      case EK::Field: {
        std::string path;
        if (art_path(e, path)) return column(path, e.type);
        return expr(*e.kids[0], kPrimary) + "." + cpp_name(e.text, false);
      }
      case EK::Index:
        return expr(*e.kids[0], kPrimary) + "[" + expr(*e.kids[1], 0) + "]";
      case EK::Call:
        return call_expr(e);
      case EK::Unary:
        if (e.text == "!") return wrap_if(kUnary < parent, "!" + test(*e.kids[0], kUnary));
        if (e.type->kind == TK::Int) return "mol::neg(" + as(*e.kids[0], e.type, 0) + ")";
        return wrap_if(kUnary < parent, "-" + expr(*e.kids[0], kPrimary));
      case EK::Binary:
        return binary(e, parent);
      case EK::If: {
        std::string text = test(*e.kids[0], kTernary + 1) + " ? " + as(*e.kids[1], e.type, kTernary + 1) + " : " + as(*e.kids[2], e.type, kTernary);
        return wrap_if(kTernary < parent || parent == kTernary + 1, text);
      }
      case EK::Paren: {
        const Expr& inner = *e.kids[0];
        if (inner.kind == EK::Paren) return expr(inner, parent);
        return "(" + as(inner, e.type, 0) + ")";
      }
      case EK::Fold:
        return fold(e, "");
      default:
        throw Unsupported{"`" + format_expr(e) + "` has no C++ yet"};
    }
  }

  // --- Statements ---

  void block(const Block& b, int depth, std::string& out) {
    for (const StmtP& s : b.stmts) stmt(*s, depth, out);
  }

  void stmt(const Stmt& s, int depth, std::string& out) {
    indent_ = depth;
    switch (s.kind) {
      case SK::Let:
        out += pad(depth) + "const " + cpp_type(s.a->type) + " " + cpp_name(s.name, in_rule_) + " = " + expr(*s.a, 0) + ";\n";
        break;
      case SK::Return:
        out += pad(depth) + "return " + as(*s.a, current_ret_, 0) + ";\n";
        break;
      case SK::Assign:
        out += pad(depth) + expr(*s.a, 0) + " = " + as(*s.b, s.a->type, 0) + ";\n";
        break;
      case SK::If:
        out += pad(depth) + "if (" + test(*s.a, 0) + ") {\n";
        block(s.then_block, depth + 1, out);
        indent_ = depth;
        if_tail(s, depth, out);
        break;
      default:
        throw Unsupported{"this statement has no C++ yet"};
    }
  }

  void if_tail(const Stmt& s, int depth, std::string& out) {
    if (!s.has_else) {
      out += pad(depth) + "}\n";
      return;
    }
    if (s.else_is_if) {
      const Stmt& next = *s.else_block.stmts[0];
      out += pad(depth) + "} else if (" + test(*next.a, 0) + ") {\n";
      block(next.then_block, depth + 1, out);
      if_tail(next, depth, out);
      return;
    }
    out += pad(depth) + "} else {\n";
    block(s.else_block, depth + 1, out);
    out += pad(depth) + "}\n";
  }

  // --- Pieces ---

  std::string source_line(const Decl& d) { return source_ + ":" + std::to_string(d.span.line); }

  void piece_const(Decl& d) {
    if (d.stub) return;
    try {
      global_ = true;
      indent_ = 0;
      bool plain = !has_call(*d.value);
      std::string value = as(*d.value, d.vtype, 0);
      global_ = false;
      std::string type = cpp_type(d.vtype);
      consts_[&d] = "// const " + d.name + ". From " + source_line(d) + ".\n" + (plain ? "inline constexpr " : "inline const ") + type + " " + cpp_name(d.name, false) + " = " + value + ";\n";
    } catch (const Unsupported& u) {
      global_ = false;
      skip(d.span, "const " + d.name, u.reason);
    }
  }

  bool has_call(const Expr& e) {
    if (e.kind == EK::Call || e.kind == EK::Fold) return true;
    if (e.kind == EK::Name && e.ref == Ref::Const && e.decl != nullptr && consts_.count(e.decl) != 0 && consts_[e.decl].find("constexpr") == std::string::npos) return true;
    for (const ExprP& kid : e.kids) {
      if (has_call(*kid)) return true;
    }
    return false;
  }

  void piece_fn(Decl& d) {
    if (d.stub) return;
    try {
      in_rule_ = false;
      current_ret_ = d.vtype;
      std::string ret = cpp_type(d.vtype);
      std::string params;
      for (size_t i = 0; i < d.params.size(); i += 1) params += (i > 0 ? ", " : "") + param_decl(d.params[i].resolved, cpp_name(d.params[i].name, false));
      std::string sig = "inline " + ret + " " + cpp_name(d.name, false) + "(" + params + ")";
      std::string body;
      block(d.body, 1, body);
      prototypes_ += sig + ";\n";
      fns_ += "// fn " + d.name + ". From " + source_line(d) + ".\n" + sig + " {\n" + body + "}\n\n";
    } catch (const Unsupported& u) {
      skip(d.span, "fn " + d.name, u.reason);
    }
  }

  void piece_kind(Decl& kind) {
    std::string table = kind.name + "s";
    for (DeclP& m : kind.members) {
      if (m->kind == DK::Rule) {
        piece_rule(kind, *m, table);
        continue;
      }
      std::string id = kind.name + "." + (m->name.empty() ? format_header(*m) : m->name);
      if (m->kind == DK::On) skip(m->span, id, "events have no queue in C++ yet");
      if (m->kind == DK::Draw || m->kind == DK::Show) skip(m->span, kind.name + ": " + format_header(*m), "draw and show need the renderer");
      if (m->kind == DK::Join) skip(m->span, kind.name + ": " + format_header(*m), "faces have no C++ yet");
      if (m->kind == DK::Always) skip(m->span, kind.name + ": " + format_header(*m), "always lines are tested, and that test isn't built yet");
      if (m->kind == DK::Home) skip(m->span, id, "home calls have no C++ yet");
      if (m->kind == DK::SpawnEach) skip(m->span, kind.name + ": " + format_header(*m), "spawn has no C++ yet");
    }
  }

  void piece_rule(Decl& kind, Decl& rule, const std::string& table) {
    std::string id = kind.name + "." + rule.name;
    try {
      in_rule_ = true;
      uses_tick_ = false;
      rule_columns_.clear();
      if (rule.every) throw Unsupported{"`every` isn't lowered yet"};
      std::string body;
      if (rule.cond) {
        indent_ = 2;
        body += pad(2) + "if (!(" + test(*rule.cond, 0) + ")) continue;\n";
      }
      block(rule.body, 2, body);
      std::string params = table + "& t";
      if (uses_tick_) params += ", int64_t tick";
      std::string text = "// rule " + rule.name + ". From " + source_line(rule) + ", " + id + ".\n";
      text += "inline void " + rule.name + "(" + params + ") {\n";
      text += "  for (size_t r = 0; r < t.count; r += 1) {\n" + body + "  }\n}\n\n";
      rules_ += text;
      auto& columns = tables_[table];
      for (const auto& c : rule_columns_) {
        if (std::find(columns.begin(), columns.end(), c) == columns.end()) columns.push_back(c);
      }
      if (std::find(table_order_.begin(), table_order_.end(), table) == table_order_.end()) table_order_.push_back(table);
    } catch (const Unsupported& u) {
      skip(rule.span, id, u.reason);
    }
    in_rule_ = false;
  }

  std::string struct_text(Decl& d) {
    std::string guard = "MOLTEN_TYPE_" + d.name;
    std::string out = "#ifndef " + guard + "\n#define " + guard + "\n";
    if (d.kind == DK::TypeEnum) {
      out += "enum class " + d.name + " {";
      for (size_t i = 0; i < d.names.size(); i += 1) out += (i > 0 ? ", " : " ") + cpp_name(d.names[i], false);
      out += " };\n";
    } else {
      out += "struct " + d.name + " {\n";
      for (DeclP& f : d.members) out += "  " + cpp_type(f->vtype) + " " + cpp_name(f->name, false) + "{};\n";
      out += "};\n";
    }
    return out + "#endif\n";
  }

  std::string header(const std::string& source) {
    std::string out = "// Generated by molten from " + source + ". Change the source, not this file.\n";
    out += "// Build with -ffp-contract=off. molten.hpp says why.\n#pragma once\n#include \"molten.hpp\"\n\n";

    // Types live in the module that declared them. Group them by that module, in order of first need.
    std::vector<std::string> spaces;
    std::map<std::string, std::string> by_space;
    auto add = [&](const std::string& space, const std::string& text) {
      if (by_space.count(space) == 0) spaces.push_back(space);
      by_space[space] += text;
    };
    for (Decl* d : needed_types_) add(namespace_of(home_[d]->name), struct_text(*d));
    for (Decl* d : needed_stubs_) {
      std::string params;
      for (size_t i = 0; i < d->params.size(); i += 1) params += (i > 0 ? ", " : "") + param_decl(d->params[i].resolved, cpp_name(d->params[i].name, false));
      std::string ret = cpp_type(d->vtype);
      add(namespace_of(home_[d]->name), "// stub " + d->name + ": the engine must provide this. It's declared in stubs.mol and has no body yet.\n" + ret + " " + d->name + "(" + params + ");\n");
    }
    for (const std::string& space : spaces) out += "namespace " + space + " {\n\n" + by_space[space] + "\n}  // namespace " + space + "\n\n";

    std::string ns = namespace_of(module_.name);
    out += "namespace " + ns + " {\n\n";
    for (const std::string& table : table_order_) {
      out += "// One table, one column per field a lowered rule touches. Only those columns exist yet.\n";
      out += "struct " + table + " {\n";
      for (const auto& c : tables_[table]) out += "  std::vector<" + c.second + "> " + c.first + ";\n";
      out += "  size_t count = 0;\n};\n\n";
    }
    if (!prototypes_.empty()) out += prototypes_ + "\n";
    for (Decl* d : const_order()) out += consts_[d] + "\n";
    out += fns_ + rules_;
    out += "}  // namespace " + ns + "\n";
    return out;
  }

  // Each const after everything it reads, including through fns, so startup order is right.
  std::vector<Decl*> const_order() {
    std::vector<Decl*> out;
    std::set<Decl*> seen;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Const && consts_.count(d.get()) != 0) visit_const(d.get(), seen, out);
    }
    return out;
  }

  void visit_const(Decl* d, std::set<Decl*>& seen, std::vector<Decl*>& out) {
    if (!seen.insert(d).second) return;
    for (Decl* read : d->reads) visit_const(read, seen, out);
    if (d->kind == DK::Const && consts_.count(d) != 0) out.push_back(d);
  }

  const Project& project_;
  Module& module_;
  std::string source_;
  std::map<const Decl*, Module*> home_;
  std::vector<NotLowered> skipped_;
  std::vector<Decl*> needed_types_;
  std::vector<Decl*> needed_stubs_;
  std::map<Decl*, std::string> consts_;
  std::string prototypes_, fns_, rules_;
  std::map<std::string, std::vector<std::pair<std::string, std::string>>> tables_;
  std::vector<std::string> table_order_;
  std::vector<std::pair<std::string, std::string>> rule_columns_;
  const Type* current_ret_ = nullptr;
  bool in_rule_ = false;
  bool uses_tick_ = false;
  bool global_ = false;
  int indent_ = 1;
  int fold_depth_ = 0;
};

}  // namespace

LoweredCpp lower_cpp(const Project& project, Module& module) { return Lowering(project, module).run(); }

}  // namespace molten
