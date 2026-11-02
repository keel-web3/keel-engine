#include "types.hpp"

#include <cstdint>

namespace molten {

const Type* Types::add(Type t) {
  all_.push_back(std::make_unique<Type>(std::move(t)));
  return all_.back().get();
}

const Type* Types::intern(const std::string& key, Type t) {
  auto it = made_.find(key);
  if (it != made_.end()) return it->second;
  const Type* made = add(std::move(t));
  made_[key] = made;
  return made;
}

Types::Types() {
  auto simple = [&](TK kind, const char* name) {
    Type t;
    t.kind = kind;
    t.name = name;
    return add(t);
  };
  auto integer = [&](const char* name, int bits, bool is_signed) {
    Type t;
    t.kind = TK::Int;
    t.name = name;
    t.bits = bits;
    t.is_signed = is_signed;
    const Type* made = add(t);
    names_[name] = made;
    return made;
  };
  auto real = [&](const char* name, int rank) {
    Type t;
    t.kind = TK::Float;
    t.name = name;
    t.rank = rank;
    const Type* made = add(t);
    names_[name] = made;
    return made;
  };
  error_ = simple(TK::Error, "<error>");
  void_ = simple(TK::Void, "nothing");
  bool_ = simple(TK::Bool, "bool");
  text_ = simple(TK::Text, "text");
  int_lit_ = simple(TK::IntLit, "integer");
  float_lit_ = simple(TK::FloatLit, "number");
  none_lit_ = simple(TK::NoneLit, "none");
  vec3_ = simple(TK::Vec3, "Vec3");
  any_ = simple(TK::Any, "any");
  names_["bool"] = bool_;
  names_["text"] = text_;
  names_["Vec3"] = vec3_;
  names_["any"] = any_;
  integer("u8", 8, false);
  integer("u16", 16, false);
  integer("u32", 32, false);
  integer("u64", 64, false);
  integer("i8", 8, true);
  integer("i16", 16, true);
  i32_ = integer("i32", 32, true);
  i64_ = integer("i64", 64, true);
  auto fixed = [&](const char* name, int frac) {
    Type t;
    t.kind = TK::Int;
    t.name = name;
    t.bits = 16;
    t.is_signed = true;
    t.frac = frac;
    names_[name] = add(t);
  };
  fixed("q8", 8);
  fixed("q4", 4);
  real("f32", 1);
  num_ = real("num", 2);
  f64_ = real("f64", 3);
}

const Type* Types::builtin(const std::string& name) const {
  auto it = names_.find(name);
  return it == names_.end() ? nullptr : it->second;
}

const Type* Types::optional(const Type* elem) {
  Type t;
  t.kind = TK::Optional;
  t.name = elem->name + "?";
  t.elem = elem;
  return intern(t.name, t);
}

const Type* Types::array(const Type* elem, long size) {
  Type t;
  t.kind = TK::Array;
  t.name = "[" + elem->name + "; " + std::to_string(size) + "]";
  t.elem = elem;
  t.size = size;
  return intern(t.name, t);
}

const Type* Types::list(const Type* elem) {
  Type t;
  t.kind = TK::List;
  t.name = "[" + elem->name + "]";
  t.elem = elem;
  return intern(t.name, t);
}

std::string number_text(Exact raw, int frac) {
  if (frac == 0) return exact_text(raw);
  // Every step is a finite decimal, so this is the value itself: floor, then the rest a digit at a time.
  Exact one = Exact(1) << frac, whole = raw >> frac, part = raw - (whole << frac);
  bool negative = raw < 0 && part != 0;
  if (negative) {
    whole += 1;
    part = one - part;
  }
  std::string out = (negative && whole == 0 ? "-0" : exact_text(whole));
  if (part == 0) return out;
  out += ".";
  for (; part != 0; part = (part * 10) % one) out += char('0' + int(part * 10 / one));
  return out;
}

const Type* Types::range(Exact lo, Exact hi, int frac, const std::string& write, bool exact) {
  Type t;
  t.kind = TK::Int;
  std::string span = number_text(lo, frac) + ".." + number_text(hi, frac);
  t.name = (frac > 0 ? "real in " + span + " step 1/" + std::to_string(1L << frac) : "int in " + span) + (write.empty() ? "" : " " + write) + (exact ? " exact" : "");
  t.ranged = true;
  t.lo = lo;
  t.hi = hi;
  t.frac = frac;
  t.write = write;
  t.exact = exact;
  t.bits = 64;  // Every range is held in 64 bits for now.
  t.is_signed = true;
  return intern(t.name, t);
}

const Type* Types::of_decl(TK kind, Decl* decl) {
  Type t;
  t.kind = kind;
  t.name = decl->name;
  t.decl = decl;
  // By declaration, not by name: two modules can each have their own `Look`.
  return intern(std::to_string(static_cast<int>(kind)) + ":" + std::to_string(reinterpret_cast<uintptr_t>(decl)), t);
}

bool widens_to(const Type* from, const Type* to) {
  if (from == to) return true;
  if (from->kind == TK::Float && to->kind == TK::Float) return from->rank <= to->rank;
  if (from->kind != TK::Int || to->kind != TK::Int) return false;
  if (from->frac != to->frac) return false;
  if (from->ranged || to->ranged) {
    Bounds a = bounds_of(from), b = bounds_of(to);
    return a.lo >= b.lo && a.hi <= b.hi;
  }
  if (from->is_signed == to->is_signed) return from->bits <= to->bits;
  return !from->is_signed && from->bits < to->bits;
}

std::string exact_text(Exact v) {
  if (v == 0) return "0";
  bool negative = v < 0;
  std::string out;
  for (; v != 0; v /= 10) {
    int digit = int(v % 10);
    out += char('0' + (digit < 0 ? -digit : digit));
  }
  if (negative) out += '-';
  return std::string(out.rbegin(), out.rend());
}

Bounds bounds_of(const Type* t) {
  if (t->ranged) return {t->lo, t->hi};
  int bits = t->bits;
  if (t->is_signed) return {-(Exact(1) << (bits - 1)), (Exact(1) << (bits - 1)) - 1};
  return {0, (Exact(1) << bits) - 1};
}

std::string hex_digits(const std::string& text) {
  std::string out = "0";  // Lowest digit first.
  for (size_t i = 2; i < text.size(); i += 1) {
    int carry = std::stoi(text.substr(i, 1), nullptr, 16);
    for (char& d : out) {
      int v = (d - '0') * 16 + carry;
      d = char('0' + v % 10);
      carry = v / 10;
    }
    for (; carry != 0; carry /= 10) out += char('0' + carry % 10);
  }
  return std::string(out.rbegin(), out.rend());
}

}  // namespace molten
