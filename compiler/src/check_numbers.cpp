// Number rules that aren't about one kind of expression: conversions, and what's known about a value's range.
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "checker.hpp"
#include "format.hpp"

namespace molten {

namespace {

const Exact kFoldLimit = Exact(1) << 120;

bool exact_ok(Exact v) { return v > -kFoldLimit && v < kFoldLimit; }

// A number literal, under any brackets and a minus.
const Expr* literal_of(const Expr& e) {
  if (e.kind == EK::Int || e.kind == EK::Float) return &e;
  if (e.kind == EK::Paren) return literal_of(*e.kids[0]);
  if (e.kind == EK::Unary && e.text == "-") return literal_of(*e.kids[0]);
  return nullptr;
}

double literal_value(const Expr& e) {
  if (e.kind == EK::Paren) return literal_value(*e.kids[0]);
  if (e.kind == EK::Unary) return -literal_value(*e.kids[0]);
  return std::strtod(e.text.c_str(), nullptr);
}

// The words a conversion can take, the first being what it did before words existed.
std::vector<std::string> cast_words(const Type* from, const Type* to) {
  if (is_float(to)) return {"near"};
  if (is_float(from)) return to->frac > 0 ? std::vector<std::string>{"near", "clamp", "known"} : std::vector<std::string>{"trunc", "floor", "ceil", "round", "clamp", "known"};
  if (from->frac > 0 && to->frac == 0) return {"floor", "ceil", "trunc", "round", "clamp", "known"};
  if (from->frac > to->frac) return {"floor", "near", "clamp", "known"};
  return {"wrap", "clamp", "known"};
}

std::string word_list(const std::vector<std::string>& words) {
  std::string out;
  for (size_t i = 0; i < words.size(); i += 1) out += (i == 0 ? "`" : i + 1 == words.size() ? " or `" : ", `") + words[i] + "`";
  return out;
}

}  // namespace

void Checker::number_fix(const Span& span, const std::string& text) { p_.number_fixes.push_back({span, text}); }

void Checker::insert_before_close(const Span& call, const std::string& text) {
  Span at = call;
  at.line = call.end_line;
  at.col = call.end_col - 1;
  at.end_col = at.col;
  number_fix(at, text);
}

// The value of an expression of whole-number literals and consts, worked out exactly. False if it isn't one.
bool Checker::fold_int(const Expr& e, Exact& out, int depth) const {
  if (depth > 12) return false;  // A const that reads itself is MOL0309, and each level here can branch.
  switch (e.kind) {
    case EK::Int: {
      Exact v = 0;
      bool hex = e.text.size() > 2 && e.text[0] == '0' && (e.text[1] == 'x' || e.text[1] == 'X');
      for (size_t i = hex ? 2 : 0; i < e.text.size(); i += 1) {
        char c = e.text[i];
        int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) return false;
        v = v * (hex ? 16 : 10) + digit;
        if (!exact_ok(v)) return false;
      }
      out = v;
      return true;
    }
    case EK::Paren:
      return fold_int(*e.kids[0], out, depth + 1);
    case EK::Unary:
      if (e.text != "-" || !fold_int(*e.kids[0], out, depth + 1)) return false;
      out = -out;
      return true;
    case EK::Name:
      if (e.ref == Ref::Const && e.decl != nullptr && e.decl->value && e.type != nullptr && e.type->frac == 0) return fold_int(*e.decl->value, out, depth + 1);
      return false;
    case EK::Field:
      if (e.ref == Ref::Const && e.decl != nullptr && e.decl->value && e.type != nullptr && e.type->frac == 0) return fold_int(*e.decl->value, out, depth + 1);
      return false;
    case EK::Binary: {
      Exact a = 0, b = 0;
      if (!fold_int(*e.kids[0], a, depth + 1) || !fold_int(*e.kids[1], b, depth + 1)) return false;
      if (e.text == "+") out = a + b;
      else if (e.text == "-") out = a - b;
      else if (e.text == "*") {
        if (a != 0 && b != 0 && (a > kFoldLimit / (b < 0 ? -b : b) || a < -kFoldLimit / (b < 0 ? -b : b))) return false;
        out = a * b;
      } else if (e.text == "<<") {
        if (b < 0 || b > 100 || a > (kFoldLimit >> int(b)) || a < -(kFoldLimit >> int(b))) return false;
        out = a * (Exact(1) << int(b));
      } else if (e.text == ">>") {
        if (b < 0 || b > 126) return false;
        out = a >> int(b);
      } else if (e.text == "&") out = a & b;
      else if (e.text == "|") out = a | b;
      else if (e.text == "xor") out = a ^ b;
      else if (e.text == "^") {
        if (b < 0 || b > 127) return false;
        out = 1;
        for (int i = 0; i < int(b); i += 1) {
          if (a != 0 && (out > kFoldLimit / (a < 0 ? -a : a) || out < -kFoldLimit / (a < 0 ? -a : a))) return false;
          out *= a;
        }
      } else return false;
      return exact_ok(out);
    }
    default:
      return false;
  }
}

namespace {

Bounds any_integer() { return {-(Exact(1) << 63), (Exact(1) << 64) - 1}; }

Bounds type_bounds(const Type* t) { return t != nullptr && t->kind == TK::Int ? bounds_of(t) : any_integer(); }

Bounds inside(const Bounds& r, const Bounds& type) { return r.lo >= type.lo && r.hi <= type.hi ? r : type; }

Exact shift_right(Exact v, int by) { return v >> (by > 126 ? 126 : by); }

bool times(Exact a, Exact b, Exact& out) {
  Exact x = a < 0 ? -a : a, y = b < 0 ? -b : b;
  if (x != 0 && y > kFoldLimit / x) return false;
  out = a * b;
  return true;
}

Bounds corners(const Bounds& a, const Bounds& b, const Bounds& type) {
  Exact r[4];
  if (!times(a.lo, b.lo, r[0]) || !times(a.lo, b.hi, r[1]) || !times(a.hi, b.lo, r[2]) || !times(a.hi, b.hi, r[3])) return type;
  return {std::min({r[0], r[1], r[2], r[3]}), std::max({r[0], r[1], r[2], r[3]})};
}

}  // namespace

// What's known about an integer or fixed-point value, in its raw units.
Bounds Checker::bounds(const Expr& e) const {
  Exact v = 0;
  if (e.type != nullptr && e.type->frac == 0 && fold_int(e, v)) return {v, v};
  Bounds type = type_bounds(e.type);
  switch (e.kind) {
    case EK::Paren:
      return bounds(*e.kids[0]);
    case EK::Name:
      // A tick is a count of frames from 0. 2^53 of them is longer than a run can last.
      if (e.ref == Ref::Builtin && e.text == "tick") return {0, (Exact(1) << 53) - 1};
      return type;
    case EK::Field: {
      if (e.text != "count" || e.kids.empty() || e.kids[0]->type == nullptr) return type;
      const Type* base = e.kids[0]->type;
      if (base->kind == TK::Array) return {base->size, base->size};
      if (base->kind == TK::List || base->kind == TK::Query) return {0, (Exact(1) << 31) - 1};
      return type;
    }
    case EK::Unary:
      if (e.text != "-" || !is_int(e.type)) return type;
      {
        Bounds a = bounds(*e.kids[0]);
        return inside({-a.hi, -a.lo}, type);
      }
    case EK::If: {
      Bounds a = bounds(*e.kids[1]), b = bounds(*e.kids[2]);
      return inside({std::min(a.lo, b.lo), std::max(a.hi, b.hi)}, type);
    }
    case EK::Call: {
      if (e.ref == Ref::Cast && !e.kids.empty() && e.kids.size() > 1 && e.kids[1]->type != nullptr && is_int(e.kids[1]->type) && e.kids[1]->type->frac == e.type->frac) {
        Bounds a = bounds(*e.kids[1]);
        if (e.word == "clamp") return {std::min(std::max(a.lo, type.lo), type.hi), std::max(std::min(a.hi, type.hi), type.lo)};
        return inside(a, type);
      }
      if (e.ref != Ref::Builtin) return type;
      if ((e.text == "min" || e.text == "max") && e.kids.size() == 3) {
        Bounds a = bounds(*e.kids[1]), b = bounds(*e.kids[2]);
        if (e.text == "min") return inside({std::min(a.lo, b.lo), std::min(a.hi, b.hi)}, type);
        return inside({std::max(a.lo, b.lo), std::max(a.hi, b.hi)}, type);
      }
      if (e.text == "abs" && e.kids.size() == 2) {
        Bounds a = bounds(*e.kids[1]);
        Exact top = std::max(a.lo < 0 ? -a.lo : a.lo, a.hi < 0 ? -a.hi : a.hi);
        Exact low = a.lo <= 0 && a.hi >= 0 ? 0 : std::min(a.lo < 0 ? -a.lo : a.lo, a.hi < 0 ? -a.hi : a.hi);
        return inside({low, top}, type);
      }
      if (e.text == "clamp" && e.kids.size() == 4) {
        Bounds a = bounds(*e.kids[1]), lo = bounds(*e.kids[2]), hi = bounds(*e.kids[3]);
        return inside({std::min(std::max(a.lo, lo.lo), hi.lo), std::min(std::max(a.hi, lo.hi), hi.hi)}, type);
      }
      if (e.text == "wrap" && e.kids.size() == 3) {
        Bounds a = bounds(*e.kids[1]), n = bounds(*e.kids[2]);
        if (n.lo > 0) return a.lo >= 0 && a.hi < n.lo ? a : inside({0, n.hi - 1}, type);
        if (n.lo >= 0) return inside({0, std::max<Exact>(n.hi - 1, 0)}, type);  // A count of 0 gives 0.
      }
      return type;
    }
    case EK::Binary: {
      if (e.kids.size() != 2 || e.type == nullptr || !is_int(e.type)) return type;
      const std::string& op = e.text;
      Bounds a = bounds(*e.kids[0]), b = bounds(*e.kids[1]);
      if (op == "&") {
        if (a.lo >= 0 && b.lo >= 0) return inside({0, std::min(a.hi, b.hi)}, type);
        if (b.lo >= 0) return inside({0, b.hi}, type);
        if (a.lo >= 0) return inside({0, a.hi}, type);
        return type;
      }
      if (op == "|" || op == "xor") {
        if (a.lo < 0 || b.lo < 0) return type;
        Exact top = 1;
        while (top <= a.hi || top <= b.hi) top *= 2;
        return inside({0, top - 1}, type);
      }
      if (op == ">>") {
        int bits = e.type->kind == TK::Int ? e.type->bits : 64;
        if (b.lo < 0 || b.hi >= bits) b = {0, bits - 1};
        Exact lo = std::min(shift_right(a.lo, int(b.lo)), shift_right(a.lo, int(b.hi)));
        Exact hi = std::max(shift_right(a.hi, int(b.lo)), shift_right(a.hi, int(b.hi)));
        return inside({lo, hi}, type);
      }
      if (op == "<<") {
        int bits = e.type->kind == TK::Int ? e.type->bits : 64;
        if (b.lo < 0 || b.hi >= bits) return type;
        return inside(corners(a, {Exact(1) << int(b.lo), Exact(1) << int(b.hi)}, type), type);
      }
      if (op == "+") return inside({a.lo + b.lo, a.hi + b.hi}, type);
      if (op == "-") return inside({a.lo - b.hi, a.hi - b.lo}, type);
      if (op == "*") {
        Bounds r = corners(a, b, type);
        if (e.type->frac > 0) r = {r.lo >> e.type->frac, r.hi >> e.type->frac};  // Fixed point rounds down to its step.
        return inside(r, type);
      }
      return type;
    }
    default:
      return type;
  }
}

// `a + b` at a width that could have wrapped, going wider afterwards: the wider type never saw the sum.
bool Checker::wraps_before_widening(const Expr& e, const Type* to) const {
  const Expr* x = &e;
  while (x->kind == EK::Paren) x = x->kids[0].get();
  const Type* t = x->type;
  if (t == nullptr || t->kind != TK::Int || to == nullptr || to->kind != TK::Int || t->bits >= to->bits) return false;
  bool sum = x->kind == EK::Binary && (x->text == "+" || x->text == "-" || x->text == "*" || x->text == "<<" || x->text == "^");
  sum = sum || (x->kind == EK::Fold && (x->text == "sum" || x->text == "product"));
  if (!sum) return false;
  if (x->kind != EK::Binary || x->text == "^") return true;
  Exact v = 0;
  if (fold_int(*x, v)) return false;
  Bounds a = bounds(*x->kids[0]), b = bounds(*x->kids[1]), r = a;
  if (x->text == "+") r = {a.lo + b.lo, a.hi + b.hi};
  else if (x->text == "-") r = {a.lo - b.hi, a.hi - b.lo};
  else if (x->text == "*") r = corners(a, b, {Exact(-1) << 126, Exact(1) << 126});
  else if (b.lo < 0 || b.hi >= t->bits) return true;
  else r = corners(a, {Exact(1) << int(b.lo), Exact(1) << int(b.hi)}, {Exact(-1) << 126, Exact(1) << 126});
  if (t->frac > 0) r = {r.lo >> t->frac, r.hi >> t->frac};
  Bounds fits = bounds_of(t);
  return r.lo < fits.lo || r.hi > fits.hi;
}

void Checker::narrow_sum(const Expr& e, const Type* to) {
  if (!wraps_before_widening(e, to)) return;
  d_.add(Code::MOL0321, e.span, "`" + format_expr(e) + "` is worked out in " + e.type->name + " and may wrap there, before it widens to " + to->name + ": convert one side first, as in `" + to->name + "(a) + b`");
  number_fix(e.span, to->name + "(" + format_expr(e) + ", wrap)");
}

bool Checker::count_is_zero(const Expr& e) const {
  Exact v = 1;
  return fold_int(e, v) && v == 0;
}

// A shift count has to be a value the width holds. `n & 31` proves itself.
void Checker::shift_count(const Expr& e, const Type* type) {
  if (type->kind != TK::Int) return;
  const Expr& count = *e.kids[1];
  Exact v = 0;
  if (fold_int(count, v) && v >= 0) return;  // MOL0313 has these.
  if (std::getenv("MOLTEN_UNPROVED_SHIFTS") != nullptr) return;  // The vectors for what a backend does with such a count.
  Bounds r = bounds(count);
  if (r.lo >= 0 && r.hi < type->bits) return;
  std::string written = format_expr(count);
  d_.add(Code::MOL0323, count.span, "this shift count is " + exact_text(r.lo) + ".." + exact_text(r.hi) + ", and " + type->name + " is " + std::to_string(type->bits) + " bits");
  number_fix(count.span, "(" + (count.kind == EK::Binary ? "(" + written + ")" : written) + " & " + std::to_string(type->bits - 1) + ")");
}

// A literal holds its value exactly, or it says so. A decimal in a real is the nearest value, as everywhere.
bool Checker::literal_exact(const Expr& e, const Type* type) const {
  if (e.kind == EK::Int && type->kind == TK::Float) {
    Exact v = 0;
    if (!fold_int(e, v)) return true;
    return type->rank == 1 ? Exact(float(v)) == v : Exact(double(v)) == v;
  }
  if (e.kind == EK::Float && type->frac > 0) {
    double scaled = std::strtod(e.text.c_str(), nullptr) * double(1 << type->frac);
    return scaled == std::floor(scaled);
  }
  return true;
}

void Checker::literal_held(const Expr& e, const Type* type) {
  if (loose_literal_ || literal_exact(e, type)) return;
  d_.add(Code::MOL0327, e.span, "`" + e.text + "` isn't a value " + type->name + " holds: write `" + type->name + "(" + e.text + ", near)` if the nearest will do");
  number_fix(e.span, type->name + "(" + e.text + ", near)");
}

// A sum of literals and consts has one answer, so it either fits or it's an error.
void Checker::folded_fits(const Expr& e, const Type* type) {
  if (type->kind != TK::Int || type->frac > 0) return;
  Exact v = 0;
  if (!fold_int(e, v)) return;
  Bounds fits = bounds_of(type);
  if (v >= fits.lo && v <= fits.hi) return;
  d_.add(Code::MOL0322, e.span, "this is " + exact_text(v) + ", which doesn't fit in " + type->name);
}

// True if every value `x` can hold is a value of `to`, with nothing changed.
bool Checker::cast_is_exact(const Expr& x, const Type* to) {
  const Type* from = x.type;
  if (from == to) return true;
  const Expr* literal = literal_of(x);
  if (is_float(from)) {
    if (literal != nullptr && is_float(to)) return true;  // A decimal is the nearest value of the type, as everywhere.
    if (is_float(to)) return from->rank <= to->rank || (from->rank >= 2 && to->rank >= 2);
    if (literal == nullptr) return false;
    double scaled = literal_value(x) * double(1 << to->frac);
    Bounds b = bounds_of(to);
    return scaled == std::floor(scaled) && scaled >= double(b.lo) && scaled <= double(b.hi);
  }
  Bounds r = bounds(x);
  if (is_float(to)) {
    if (from->frac > 0) return true;
    Exact limit = Exact(1) << (to->rank == 1 ? 24 : 53);
    return r.lo >= -limit && r.hi <= limit;
  }
  int by = to->frac - from->frac;
  if (by < 0) {
    Exact unit = Exact(1) << -by;
    if (r.lo != r.hi || r.lo % unit != 0) return false;
    r.lo /= unit;
    r.hi /= unit;
  } else {
    r.lo *= Exact(1) << by;
    r.hi *= Exact(1) << by;
  }
  Bounds fits = bounds_of(to);
  return r.lo >= fits.lo && r.hi <= fits.hi;
}

const Type* Checker::check_cast(Expr& e, const Type* cast) {
  const std::string name = e.kids[0]->text;
  e.ref = Ref::Cast;
  if (e.kids.size() == 3) {
    Expr& word = *e.kids[2];
    if (word.kind != EK::Name || !e.arg_names[1].empty() || e.arg_mut[1]) {
      d_.add(Code::MOL0304, word.span, "a conversion takes a value and a word, as in `" + name + "(x, wrap)`");
      return t_.error();
    }
    e.word = word.text;
    e.kids.pop_back();
    e.arg_names.pop_back();
    e.arg_mut.pop_back();
  }
  if (!arg_count(e, 1, name)) return t_.error();
  Expr& value = *e.kids[1];
  bool literal = literal_of(value) != nullptr && value.kind != EK::Paren;
  bool wide = cast == t_.builtin("i64") || cast == t_.builtin("u64");
  const Type* from = check(value);
  Exact folded = 0;
  bool sum_of_literals = from->kind == TK::IntLit && fold_int(value, folded);
  // Literals are worked out at their own size, so a word on them has the whole value to act on.
  if (sum_of_literals && wide && e.word.empty()) settle(value, cast);
  else if (sum_of_literals && is_float(cast) && folded >= (Exact(1) << 64)) {
    // Past every integer: a hex literal is its value in a real.
    bool loose = loose_literal_;
    loose_literal_ = e.word == "near";
    settle(value, cast);
    loose_literal_ = loose;
  } else if (sum_of_literals && (folded > 2147483647 || folded < -(Exact(1) << 31))) settle(value, folded < (Exact(1) << 63) ? t_.i64() : t_.builtin("u64"));
  else if (from->kind == TK::IntLit && is_float(cast) && e.word.empty()) settle(value, cast);  // `f64(round(x))` is a real all the way.
  else default_type(value);
  from = value.type;
  if (from->kind == TK::Error) return cast;
  if (!is_numeric(from)) {
    d_.add(Code::MOL0317, value.span, "can't convert " + from->name + " to " + name);
    return t_.error();
  }
  std::vector<std::string> words = cast_words(from, cast);
  if (!e.word.empty()) {
    bool known_word = false;
    for (const char* w : {"wrap", "clamp", "trunc", "floor", "ceil", "round", "near", "known"}) known_word = known_word || e.word == w;
    if (!known_word) {
      d_.add(Code::MOL0304, e.span, "`" + e.word + "` isn't a conversion word. From " + from->name + " to " + name + " it's " + word_list(words));
      return t_.error();
    }
    if (std::find(words.begin(), words.end(), e.word) == words.end()) {
      d_.add(Code::MOL0319, e.span, "`" + e.word + "` doesn't apply from " + from->name + " to " + name + ": use " + word_list(words));
      return cast;
    }
  } else if (!cast_is_exact(value, cast)) {
    bool literal_loss = literal && (is_float(cast) || literal_of(value)->kind == EK::Float) && (cast->frac > 0 || is_float(from) == false);
    d_.add(literal_loss ? Code::MOL0327 : Code::MOL0319, e.span, "`" + format_expr(e) + "` can lose a value of " + from->name + ": say which with " + word_list(words));
    insert_before_close(e.span, ", " + words[0]);
    return cast;
  } else if (cast->kind == TK::Int) {
    narrow_sum(value, cast);
  }
  // A number literal becomes the type at once, so it reaches a target with no reals as a raw value.
  if (literal && cast->frac > 0 && (e.word.empty() || e.word == "near")) {
    check(value);
    loose_literal_ = !e.word.empty();
    settle(value, cast);
    loose_literal_ = false;
  }
  return cast;
}

}  // namespace molten
