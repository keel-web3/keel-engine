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
  if (depth > 32) return false;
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

// What's known about an integer or fixed-point value, in its raw units.
Bounds Checker::bounds(const Expr& e) const {
  Exact v = 0;
  if (e.type != nullptr && e.type->frac == 0 && fold_int(e, v)) return {v, v};
  if (e.kind == EK::Paren) return bounds(*e.kids[0]);
  // A tick is a count of frames from 0. 2^53 of them is longer than a run can last.
  if (e.kind == EK::Name && e.ref == Ref::Builtin && e.text == "tick") return {0, (Exact(1) << 53) - 1};
  return bounds_of(e.type);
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
  bool whole_literal = literal && literal_of(value)->kind == EK::Int;
  bool wide = cast == t_.builtin("i64") || cast == t_.builtin("u64");
  const Type* from = nullptr;
  if (whole_literal && wide && e.word != "wrap" && e.word != "clamp") from = expect(value, cast);  // A literal in a 64-bit cast is that wide already: `i64(5000000000)` has no 32-bit step.
  else from = settled(value);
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
    d_.add(Code::MOL0319, e.span, "`" + format_expr(e) + "` can lose a value of " + from->name + ": say which with " + word_list(words));
    insert_before_close(e.span, ", " + words[0]);
    return cast;
  }
  // A number literal becomes the type at once, so it reaches a target with no reals as a raw value.
  if (literal && cast->frac > 0 && (e.word.empty() || e.word == "near")) {
    check(value);
    settle(value, cast);
  }
  return cast;
}

}  // namespace molten
