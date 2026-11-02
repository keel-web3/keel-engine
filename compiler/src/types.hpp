// Molten's types. Each distinct type is one object, so types compare by pointer.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ast.hpp"

namespace molten {

// An exact whole number, wider than any value the language holds.
__extension__ typedef __int128 Exact;
std::string exact_text(Exact v);
// A raw value of `frac` fraction bits, written as the number it is.
std::string number_text(Exact raw, int frac);

enum class TK {
  Error,     // Already reported. It matches anything, so one mistake gives one error.
  Void,
  Bool,
  Text,
  Int,       // bits, is_signed
  Float,     // f32, num, f64. `rank` orders them.
  IntLit,    // An integer not settled yet: a literal, tick, TICK or round(). It takes its type from what's around it.
  FloatLit,  // A real number not settled yet.
  NoneLit,   // `none` with no known optional around it.
  Vec3,
  Struct,    // type, event or state: `decl` lists the fields
  Enum,      // decl->names
  Optional,  // elem
  Array,     // elem, size
  List,      // elem
  Query,     // A set of rows of a face.
  Row,       // One row of a face.
  KindRow,   // `self`
  Recipe,
  Space,
  Any,       // Only in stub parameters: an engine call that takes several shapes.
};

struct Type {
  TK kind = TK::Error;
  std::string name;
  int bits = 0;
  bool is_signed = false;
  int rank = 0;
  int frac = 0;  // Fixed point: an Int whose raw value counts 1/2^frac. 0 for a plain integer.
  // A range type: `int in lo..hi`, or a real with a step. lo and hi are raw values, and they're the whole of what it holds.
  bool ranged = false;
  Exact lo = 0, hi = 0;
  std::string write;  // wraps or saturates: what a write outside the range does.
  bool exact = false;  // Nothing written to it may have rounded.
  const Type* elem = nullptr;
  long size = 0;
  Decl* decl = nullptr;
};

class Types {
 public:
  Types();
  const Type* error() const { return error_; }
  const Type* void_type() const { return void_; }
  const Type* bool_type() const { return bool_; }
  const Type* text() const { return text_; }
  const Type* int_lit() const { return int_lit_; }
  const Type* float_lit() const { return float_lit_; }
  const Type* none_lit() const { return none_lit_; }
  const Type* vec3() const { return vec3_; }
  const Type* any() const { return any_; }
  const Type* i32() const { return i32_; }
  const Type* i64() const { return i64_; }
  const Type* num() const { return num_; }
  const Type* f64() const { return f64_; }

  // A built-in type by its Molten name, or null.
  const Type* builtin(const std::string& name) const;
  const Type* optional(const Type* elem);
  const Type* array(const Type* elem, long size);
  const Type* list(const Type* elem);
  const Type* of_decl(TK kind, Decl* decl);
  // One type for each range. `write` and `exact` belong to what's declared, so a sum's type has neither.
  const Type* range(Exact lo, Exact hi, int frac = 0, const std::string& write = "", bool exact = false);

 private:
  const Type* add(Type t);
  const Type* intern(const std::string& key, Type t);
  std::vector<std::unique_ptr<Type>> all_;
  std::map<std::string, const Type*> names_;
  std::map<std::string, const Type*> made_;
  const Type* error_;
  const Type* void_;
  const Type* bool_;
  const Type* text_;
  const Type* int_lit_;
  const Type* float_lit_;
  const Type* none_lit_;
  const Type* vec3_;
  const Type* any_;
  const Type* i32_;
  const Type* i64_;
  const Type* num_;
  const Type* f64_;
};

// The lowest and highest raw value something can hold, both included.
struct Bounds {
  Exact lo = 0;
  Exact hi = 0;
};
Bounds bounds_of(const Type* t);  // An integer or fixed-point type.

inline bool is_int(const Type* t) { return t->kind == TK::Int || t->kind == TK::IntLit; }
inline bool is_float(const Type* t) { return t->kind == TK::Float || t->kind == TK::FloatLit; }
inline bool is_numeric(const Type* t) { return is_int(t) || is_float(t); }
inline bool is_flex(const Type* t) { return t->kind == TK::IntLit || t->kind == TK::FloatLit; }

// True if every value of `from` fits in `to` with no change.
bool widens_to(const Type* from, const Type* to);

// A hex literal in plain decimal, however long. std::stoull stops at 64 bits.
std::string hex_digits(const std::string& text);

}  // namespace molten
