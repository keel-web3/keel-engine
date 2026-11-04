// Number rules that aren't about one kind of expression: conversions, and what's known about a value's range.
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "lower_cpp.hpp"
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
// Each const a whole fold read is noted, because what's worked out from it holds for its value only.
bool Checker::fold_int(const Expr& e, Exact& out, int depth) const {
  if (depth != 0) return fold_walk(e, out, depth);
  if (fold_exact(e, out)) return true;
  // What needs one value can't have a const read as a range: that const can't move.
  if (range_hit_) value_only(e);
  return false;
}

bool Checker::fold_exact(const Expr& e, Exact& out) const {
  std::vector<const Decl*> read;
  std::vector<const Decl*>* outer = folding_;
  folding_ = &read;
  range_hit_ = false;
  bool ok = fold_walk(e, out, 0);
  folding_ = outer;
  if (ok) p_.folded_consts.insert(read.begin(), read.end());
  return ok;
}

namespace {

Exact magnitude_of(Exact v) { return v < 0 ? -v : v; }

// One step of a fold, on two values. False where the fold stops.
bool exact_binary(const std::string& op, Exact a, Exact b, Exact& out) {
  if (op == "+") out = a + b;
  else if (op == "-") out = a - b;
  else if (op == "*") {
    if (a != 0 && b != 0 && (a > kFoldLimit / magnitude_of(b) || a < -kFoldLimit / magnitude_of(b))) return false;
    out = a * b;
  } else if (op == "<<") {
    if (b < 0 || b > 100 || a > (kFoldLimit >> int(b)) || a < -(kFoldLimit >> int(b))) return false;
    out = a * (Exact(1) << int(b));
  } else if (op == ">>") {
    if (b < 0 || b > 126) return false;
    out = a >> int(b);
  } else if (op == "&") out = a & b;
  else if (op == "|") out = a | b;
  else if (op == "xor") out = a ^ b;
  else if (op == "^") {
    if (b < 0 || b > 127) return false;
    out = 1;
    for (int i = 0; i < int(b); i += 1) {
      if (a != 0 && (out > kFoldLimit / magnitude_of(a) || out < -kFoldLimit / magnitude_of(a))) return false;
      out *= a;
    }
  } else return false;
  return exact_ok(out);
}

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

bool known_op(const std::string& op) {
  for (const char* o : {"+", "-", "*", "<<", ">>", "&", "|", "xor", "^"}) {
    if (op == o) return true;
  }
  return false;
}

}  // namespace

bool Checker::fold_walk(const Expr& e, Exact& out, int depth) const {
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
      return fold_walk(*e.kids[0], out, depth + 1);
    case EK::Unary:
      if (e.text != "-" || !fold_walk(*e.kids[0], out, depth + 1)) return false;
      out = -out;
      return true;
    case EK::Name:
    case EK::Field:
      if (e.ref != Ref::Const || e.decl == nullptr || !e.decl->value || e.type == nullptr || e.type->frac != 0) return false;
      if (ranged(e.decl) != nullptr) return range_hit_ = true, false;
      if (folding_ != nullptr) folding_->push_back(e.decl);
      if (!fold_walk(*e.decl->value, out, depth + 1)) return false;
      p_.folded_values[e.decl] = out;
      return true;
    case EK::Binary: {
      Exact a = 0, b = 0;
      if (!fold_walk(*e.kids[0], a, depth + 1) || !fold_walk(*e.kids[1], b, depth + 1)) return false;
      return exact_binary(e.text, a, b, out);
    }
    default:
      return false;
  }
}

// --- A play build's range search: a const read as every value in a range, rather than its own. ---

const Bounds* Checker::ranged(const Decl* d) const {
  if (p_.probe == nullptr) return nullptr;
  auto it = p_.probe->ranges.find(d);
  return it == p_.probe->ranges.end() ? nullptr : &it->second;
}

// What an expression of literals and consts can be, with each const read as a range for what it is: one value, or a range.
// False when it isn't one, as a fold is false.
bool Checker::fold_span(const Expr& e, Bounds& out) const {
  Exact v = 0;
  if (fold_exact(e, v)) return out = {v, v}, true;
  if (!range_hit_) return false;
  int got = span_walk(e, out, 0);
  if (got == 2) value_only(e);
  return got == 1;
}

// 0: not literals and consts, so no value of a const makes it a fold. 1: `out` holds every value it can be.
// 2: literals and consts, and some values would fold and others wouldn't, or nothing here bounds it.
int Checker::span_walk(const Expr& e, Bounds& out, int depth) const {
  if (depth > 12) return 0;
  switch (e.kind) {
    case EK::Int: {
      Exact v = 0;
      if (!fold_walk(e, v, depth)) return 0;
      out = {v, v};
      return 1;
    }
    case EK::Paren:
      return span_walk(*e.kids[0], out, depth + 1);
    case EK::Unary: {
      if (e.text != "-") return 0;
      int got = span_walk(*e.kids[0], out, depth + 1);
      out = {-out.hi, -out.lo};
      return got;
    }
    case EK::Name:
    case EK::Field:
      if (e.ref != Ref::Const || e.decl == nullptr || !e.decl->value || e.type == nullptr || e.type->frac != 0) return 0;
      if (const Bounds* r = ranged(e.decl)) return out = *r, 1;
      return span_walk(*e.decl->value, out, depth + 1);
    case EK::Binary: {
      Bounds a, b;
      int left = span_walk(*e.kids[0], a, depth + 1);
      if (left == 0) return 0;
      int right = span_walk(*e.kids[1], b, depth + 1);
      if (right == 0 || !known_op(e.text)) return 0;
      if (left == 2 || right == 2) return 2;
      const std::string& op = e.text;
      if (a.lo == a.hi && b.lo == b.hi) {
        Exact v = 0;
        if (!exact_binary(op, a.lo, b.lo, v)) return 0;
        return out = {v, v}, 1;
      }
      Exact r[4];
      if (op == "+") out = {a.lo + b.lo, a.hi + b.hi};
      else if (op == "-") out = {a.lo - b.hi, a.hi - b.lo};
      else if (op == "*" || op == "<<") {
        if (op == "<<") {
          if (b.lo < 0 || b.hi > 100) return 2;
          b = {Exact(1) << int(b.lo), Exact(1) << int(b.hi)};
        }
        if (!times(a.lo, b.lo, r[0]) || !times(a.lo, b.hi, r[1]) || !times(a.hi, b.lo, r[2]) || !times(a.hi, b.hi, r[3])) return 2;
        out = {std::min({r[0], r[1], r[2], r[3]}), std::max({r[0], r[1], r[2], r[3]})};
      } else if (op == ">>") {
        if (b.lo < 0 || b.hi > 126) return 2;
        out = {std::min(a.lo >> int(b.lo), a.lo >> int(b.hi)), std::max(a.hi >> int(b.lo), a.hi >> int(b.hi))};
      } else if (op == "&" && (a.lo >= 0 || b.lo >= 0)) {
        out = {0, a.lo >= 0 && b.lo >= 0 ? std::min(a.hi, b.hi) : a.lo >= 0 ? a.hi : b.hi};
      } else if (op == "&" || op == "|" || op == "xor") {
        // Whatever the bits do, nothing above the highest one either side can use.
        Exact top = 1;
        while (top <= a.hi || top <= b.hi || top < -a.lo || top < -b.lo) top *= 2;
        out = {a.lo < 0 || b.lo < 0 ? -top : 0, top - 1};
      } else {
        // A power of a range, to one known power.
        if (b.lo != b.hi || b.lo < 0 || b.lo > 127) return 2;
        Exact ends[2];
        Exact low = a.lo <= 0 && a.hi >= 0 ? 0 : std::min(magnitude_of(a.lo), magnitude_of(a.hi));
        Exact sides[2] = {b.lo % 2 == 1 ? a.lo : low, b.lo % 2 == 1 ? a.hi : std::max(magnitude_of(a.lo), magnitude_of(a.hi))};
        for (int i = 0; i < 2; i += 1) {
          if (!exact_binary("^", sides[i], b.lo, ends[i])) return 2;
        }
        out = {ends[0], ends[1]};
      }
      return exact_ok(out.lo) && exact_ok(out.hi) ? 1 : 2;
    }
    default:
      return 0;
  }
}

// A fold that needs a const's one value, where that const is read as a range: it can't move.
void Checker::value_only(const Expr& e) const {
  if (p_.probe == nullptr || trying_) return;
  Bounds ignored;
  if (span_walk(e, ignored, 0) == 0) return;  // It wouldn't fold at any value.
  p_.probe->breaks.push_back({e.span, value_why_ != nullptr ? value_why_ : "`" + format_expr(e) + "` is worked out from one value", false, {}});
}

// A check that doesn't hold for every value of the ranges. For the const under search, how far it could go with the
// check holding: the lowest low up to its value, then the highest high from there. Each range check only widens with
// its ranges, so halving finds each end.
void Checker::narrow(const Span& at, const std::string& why, const std::function<bool()>& holds) const {
  RangeProbe* probe = p_.probe;
  if (probe == nullptr || trying_) return;
  RangeBreak found{at, why, false, {}};
  auto it = probe->searching != nullptr ? probe->ranges.find(probe->searching) : probe->ranges.end();
  if (it != probe->ranges.end()) {
    Bounds keep = it->second;
    Exact v = probe->value;
    trying_ = true;
    const auto with = [&](Exact lo, Exact hi) {
      it->second = {lo, hi};
      return holds();
    };
    if (with(v, v)) {
      Exact pass = v, fail = keep.lo - 1;
      while (pass - fail > 1) {
        Exact mid = fail + (pass - fail) / 2;
        (with(mid, v) ? pass : fail) = mid;
      }
      Exact lo = pass;
      pass = v, fail = keep.hi + 1;
      while (fail - pass > 1) {
        Exact mid = pass + (fail - pass) / 2;
        (with(lo, mid) ? pass : fail) = mid;
      }
      found.narrows = true;
      found.fits = {lo, pass};
    }
    it->second = keep;
    trying_ = false;
  }
  probe->breaks.push_back(found);
}

// What's known about an integer or fixed-point value, in its raw units.
Bounds Checker::bounds(const Expr& e) const {
  Bounds folded;
  if (e.type != nullptr && e.type->frac == 0 && fold_span(e, folded)) return folded;
  Bounds type = type_bounds(e.type);
  if (e.type != nullptr && e.type->frac > 0 && (e.kind == EK::Int || e.kind == EK::Float)) {
    Exact raw = fixed_raw(std::strtod(e.text.c_str(), nullptr), e.type->frac);
    return {raw, raw};
  }
  switch (e.kind) {
    case EK::Paren:
      return bounds(*e.kids[0]);
    case EK::Name:
      // A tick is a count of frames from 0. 2^53 of them is longer than a run can last.
      if (e.ref == Ref::Builtin && e.text == "tick") return {0, (Exact(1) << 53) - 1};
      if (e.ref == Ref::Local) {
        for (size_t i = c_.locals.size(); i > 0; i -= 1) {
          const Local& l = c_.locals[i - 1];
          if (l.name == e.text) return l.has_bounds ? l.bounds : type;
        }
      }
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
      if (e.text == "clz") return inside({0, e.kids[1]->type->bits}, type);
      if (e.text == "div" && e.kids.size() == 3) {
        Bounds a = bounds(*e.kids[1]), n = bounds(*e.kids[2]);
        if (n.lo <= 0 && n.hi >= 0) return type;
        std::vector<Exact> ends = {a.lo / n.lo, a.lo / n.hi, a.hi / n.lo, a.hi / n.hi};
        return inside({*std::min_element(ends.begin(), ends.end()), *std::max_element(ends.begin(), ends.end())}, type);
      }
      if (e.text == "rem" && e.kids.size() == 3) {
        Bounds a = bounds(*e.kids[1]), n = bounds(*e.kids[2]);
        if (n.lo <= 0 && n.hi >= 0 && !e.type->ranged) return type;
        Exact most = std::max(n.lo < 0 ? -n.lo : n.lo, n.hi < 0 ? -n.hi : n.hi) - 1;
        return inside({a.lo < 0 ? std::max(a.lo, -most) : Exact(0), a.hi > 0 ? std::min(a.hi, most) : Exact(0)}, type);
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
      }
      if (op == "&" || op == "|" || op == "xor") {
        // Whatever the bits do, nothing above the highest one either side can use.
        Exact top = 1;
        while (top <= a.hi || top <= b.hi || top < -a.lo || top < -b.lo) top *= 2;
        return inside({a.lo < 0 || b.lo < 0 ? -top : 0, top - 1}, type);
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
      if (op == "/" && e.type->frac > 0 && (b.lo > 0 || b.hi < 0)) {
        // Towards 0, as qdiv does. It moves one way with each side while the count keeps its sign.
        Exact top = a.hi * (Exact(1) << e.type->frac), low = a.lo * (Exact(1) << e.type->frac);
        Exact r[4] = {low / b.lo, low / b.hi, top / b.lo, top / b.hi};
        return inside({std::min({r[0], r[1], r[2], r[3]}), std::max({r[0], r[1], r[2], r[3]})}, type);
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
  Bounds folded;
  if (fold_span(*x, folded)) return false;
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
  narrow(e.span, "`" + format_expr(e) + "` has to fit in " + e.type->name + " before it widens", [&] { return !wraps_before_widening(e, to); });
  d_.add(Code::MOL0321, e.span, "`" + format_expr(e) + "` is worked out in " + e.type->name + " and may wrap there, before it widens to " + to->name + ": convert one side first, as in `" + to->name + "(a) + b`");
  number_fix(e.span, to->name + "(" + format_expr(e) + ", wrap)");
}

bool Checker::count_is_zero(const Expr& e) const {
  Bounds folded;
  bool zero = false;
  if (fold_span(e, folded)) {
    zero = folded.lo <= 0 && folded.hi >= 0;
    if (zero && folded.lo == folded.hi) return true;
  } else if (e.type != nullptr && e.type->ranged) {
    // A machine type says nothing about its value. A range does, so it can't be left to give 0.
    Bounds r = bounds(e);
    zero = r.lo <= 0 && r.hi >= 0;
  }
  if (zero) narrow(e.span, "`" + format_expr(e) + "` can't be 0", [&] { return !count_is_zero(e); });
  return zero;
}

// A shift count has to be a value the width holds. `n & 31` proves itself.
void Checker::shift_count(const Expr& e, const Type* type) {
  if (type->kind != TK::Int) return;
  const Expr& count = *e.kids[1];
  Bounds folded;
  if (fold_span(count, folded) && folded.lo >= 0) return;  // MOL0313 has these.
  if (std::getenv("MOLTEN_UNPROVED_SHIFTS") != nullptr) return;  // The vectors for what a backend does with such a count.
  Bounds r = bounds(count);
  if (r.lo >= 0 && r.hi < type->bits) return;
  std::string written = format_expr(count);
  Bounds whole;
  bool constant = span_walk(count, whole, 0) == 1;  // Literals and consts shift by any count of 0 or more.
  narrow(count.span, "the shift count `" + written + "` has to be " + (constant ? "0 or more" : "0.." + std::to_string(type->bits - 1)), [&] {
    Bounds f, b = bounds(count);
    return (fold_span(count, f) && f.lo >= 0) || (b.lo >= 0 && b.hi < type->bits);
  });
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
  Bounds v;
  if (!fold_span(e, v)) return;
  Bounds fits = bounds_of(type);
  if (v.lo >= fits.lo && v.hi <= fits.hi) return;
  if (v.lo == v.hi) {
    d_.add(Code::MOL0322, e.span, "this is " + exact_text(v.lo) + ", which doesn't fit in " + type->name);
    return;
  }
  narrow(e.span, "`" + format_expr(e) + "` has to fit in " + type->name, [&] {
    Bounds now;
    return !fold_span(e, now) || (now.lo >= fits.lo && now.hi <= fits.hi);
  });
  d_.add(Code::MOL0322, e.span, "this is " + exact_text(v.lo) + ".." + exact_text(v.hi) + ", which doesn't fit in " + type->name);
}

namespace {

// A value of a real literal or a sum of them: bounds and steps of `real` are written as numbers.
bool fold_real(const Expr& e, double& out) {
  switch (e.kind) {
    case EK::Int:
    case EK::Float:
      out = std::strtod(e.text.c_str(), nullptr);
      if (e.text.size() > 2 && (e.text[1] == 'x' || e.text[1] == 'X')) out = double(std::strtoull(e.text.c_str(), nullptr, 16));
      return true;
    case EK::Paren:
      return fold_real(*e.kids[0], out);
    case EK::Unary:
      if (e.text != "-" || !fold_real(*e.kids[0], out)) return false;
      out = -out;
      return true;
    case EK::Binary: {
      double a = 0, b = 0;
      if (!fold_real(*e.kids[0], a) || !fold_real(*e.kids[1], b)) return false;
      if (e.text == "+") out = a + b;
      else if (e.text == "-") out = a - b;
      else if (e.text == "*") out = a * b;
      else if (e.text == "/") out = a / b;
      else if (e.text == "^") out = std::pow(a, b);
      else return false;
      return true;
    }
    default:
      return false;
  }
}

}  // namespace

const Type* Checker::range_type(const TypeRef& ref) {
  const Exact top = (Exact(1) << 63) - 1;
  int frac = 0;
  if (ref.name == "real") {
    double step = 0;
    if (!ref.step) {
      d_.add(Code::MOL0326, ref.span, "a `real` holds no value until it has a step, as in `real in 0..1 step 1/256`");
      return nullptr;
    }
    if (!fold_real(*ref.step, step) || step <= 0 || step >= 1 || std::frexp(step, &frac) != 0.5) {
      d_.add(Code::MOL0326, ref.step->span, "`" + format_expr(*ref.step) + "` isn't 1/2^n: steps are powers of two for now");
      return nullptr;
    }
    frac = 1 - frac;
    if (frac > 24) {
      d_.add(Code::MOL0326, ref.step->span, "a step stops at 1/2^24 for now");
      return nullptr;
    }
    double low = 0, high = 0;
    if (!fold_real(*ref.low, low) || !ref.high || !fold_real(*ref.high, high)) {
      d_.add(Code::MOL0320, ref.span, "a range is two numbers the compiler can work out");
      return nullptr;
    }
    return t_.range(Exact(std::ceil(low * double(1L << frac))), Exact(std::floor(high * double(1L << frac))), frac, ref.write, ref.exact);
  }
  check(*ref.low);
  if (ref.high) check(*ref.high);
  Exact low = 0, high = top;
  value_why_ = "it's an end of a range type, which sets how values are held";
  bool folded = fold_int(*ref.low, low) && (!ref.high || fold_int(*ref.high, high));
  value_why_ = nullptr;
  if (!folded) {
    d_.add(Code::MOL0320, ref.span, "a range is two whole numbers the compiler can work out");
    return nullptr;
  }
  if (low > high || low < -(Exact(1) << 63) || high > top) {
    d_.add(Code::MOL0320, ref.span, "`" + exact_text(low) + ".." + exact_text(high) + "` isn't a range this sprint holds: it has to run low to high, inside 64 bits");
    return nullptr;
  }
  return t_.range(low, high, 0, ref.write, ref.exact);
}

// A sum with a range in it is worked out exactly, and its type is the range it can reach.
void Checker::track_range(Expr& e, const Type*& type) {
  if (type->kind != TK::Int) return;
  bool sum = e.kind == EK::Binary || e.kind == EK::Unary || e.kind == EK::If || (e.kind == EK::Call && e.ref == Ref::Builtin) || e.kind == EK::Paren;
  if (!sum || (e.kind == EK::Binary && (e.text == "==" || e.text == "!=" || e.text == "<" || e.text == "<=" || e.text == ">" || e.text == ">="))) return;
  bool any = false;
  for (const ExprP& kid : e.kids) any = any || (kid->type != nullptr && kid->type->ranged);
  if (!any) return;
  e.type = t_.range(-(Exact(1) << 125), Exact(1) << 125, type->frac);
  Bounds r = bounds(e);
  if (r.lo < -(Exact(1) << 63) || r.hi >= (Exact(1) << 63)) {
    narrow(e.span, "`" + format_expr(e) + "` has to stay inside 64 bits", [&] {
      Bounds now = bounds(e);
      return now.lo >= -(Exact(1) << 63) && now.hi < (Exact(1) << 63);
    });
    d_.add(Code::MOL0320, e.span, "`" + format_expr(e) + "` reaches " + number_text(r.lo, type->frac) + ".." + number_text(r.hi, type->frac) + ", past 64 bits");
    type = t_.error();
    e.type = type;
    return;
  }
  type = t_.range(r.lo, r.hi, type->frac);
  e.type = type;
}

// What a write to a range type does. A plain range refuses what might not fit. wraps and saturates take anything.
void Checker::write_rules(Expr& e, const Type* want) {
  if (e.type == nullptr || e.type->kind == TK::Error) return;
  if (e.type->kind != TK::Int || e.type->frac != want->frac) {
    d_.add(Code::MOL0302, e.span, e.type->name + " isn't " + want->name);
    return;
  }
  if (want->exact && rounds(e)) d_.add(Code::MOL0319, e.span, "`" + want->name + "` is exact, and `" + format_expr(e) + "` has rounded");
  if (!want->write.empty()) return;
  Bounds have = bounds(e);
  if (have.lo >= want->lo && have.hi <= want->hi) return;
  narrow(e.span, "`" + format_expr(e) + "` has to fit in " + want->name, [&] {
    Bounds now = bounds(e);
    return now.lo >= want->lo && now.hi <= want->hi;
  });
  d_.add(Code::MOL0320, e.span, "this is " + number_text(have.lo, want->frac) + ".." + number_text(have.hi, want->frac) + ", and it's going into " + want->name + ": use clamp or wrap, a wider range, or `saturates`");
}

bool Checker::rounds(const Expr& e) const {
  if (e.kind == EK::Binary && e.type != nullptr && e.type->frac > 0 && (e.text == "*" || e.text == "/")) {
    // By a whole number nothing falls off the end of a product.
    const Expr& l = *e.kids[0];
    const Expr& r = *e.kids[1];
    auto is_whole = [](const Expr& x) {
      if (x.kind != EK::Int && x.kind != EK::Float) return false;
      double v = std::strtod(x.text.c_str(), nullptr);
      return v == std::floor(v);
    };
    if (e.text == "/" || (!is_whole(l) && !is_whole(r))) return true;
  }
  if (e.kind == EK::Call && e.ref == Ref::Cast && !e.word.empty() && e.word != "clamp" && e.word != "wrap") return true;
  for (const ExprP& kid : e.kids) {
    if (kid->type != nullptr && is_numeric(kid->type) && rounds(*kid)) return true;
  }
  return false;
}

void Checker::note_return(const Expr& value) {
  if (c_.piece == nullptr || value.type == nullptr || !is_int(value.type)) return;
  Bounds r = bounds(value);
  p_.return_ranges.push_back({c_.piece->name, r.lo, r.hi});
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
  if (e.word == "bits") {
    // The same bits, so both sides have to say how many there are. `num` doesn't: a target picks.
    auto size = [](const Type* t) {
      if (t->ranged) return 0;
      if (t->kind == TK::Int) return t->bits;
      return t->rank == 1 ? 32 : t->rank == 3 ? 64 : 0;
    };
    if (size(from) == 0 || size(from) != size(cast)) d_.add(Code::MOL0319, e.span, "`bits` is between machine types of one size, and " + from->name + " to " + name + " isn't");
    return cast;
  }
  std::vector<std::string> words = cast_words(from, cast);
  if (!e.word.empty()) {
    bool known_word = false;
    for (const char* w : {"wrap", "clamp", "trunc", "floor", "ceil", "round", "near", "known", "bits"}) known_word = known_word || e.word == w;
    if (!known_word) {
      d_.add(Code::MOL0304, e.span, "`" + e.word + "` isn't a conversion word. From " + from->name + " to " + name + " it's " + word_list(words));
      return t_.error();
    }
    if (std::find(words.begin(), words.end(), e.word) == words.end()) {
      d_.add(Code::MOL0319, e.span, "`" + e.word + "` doesn't apply from " + from->name + " to " + name + ": use " + word_list(words));
      return cast;
    }
  } else if (!cast_is_exact(value, cast)) {
    narrow(e.span, "`" + format_expr(e) + "` has to hold every value of " + from->name + " as it is", [&] { return cast_is_exact(value, cast); });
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
