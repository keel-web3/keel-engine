// melt reads a subset of C++ and TypeScript with one tokenizer and one body reader, since the two differ little in the
// statements this pass takes. A body either reads to Molten whole, or the function stays as it is behind a `stub fn`.
// Every name out is a name in; the only new ones are a local's later values, x_2, because Molten's let doesn't change.
#include "melt.hpp"
#include "numbers.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>

#include "check.hpp"
#include "json.hpp"
#include "melt_check.hpp"
#include "project.hpp"

namespace molten {

namespace {

namespace fs = std::filesystem;

struct Token {
  enum Kind { Word, Number, Text, Mark, Done } kind = Done;
  std::string text;
  int line = 0;
};
using Tokens = std::vector<Token>;

bool word_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$'; }

Tokens tokens_of(const std::string& s) {
  Tokens out;
  size_t i = 0;
  int line = 1;
  bool fresh = true;
  while (i < s.size()) {
    char c = s[i];
    if (c == '\n') {
      line += 1;
      i += 1;
      fresh = true;
      continue;
    }
    if (std::isspace(static_cast<unsigned char>(c)) != 0) {
      i += 1;
      continue;
    }
    if (c == '#' && fresh) {
      while (i < s.size() && s[i] != '\n') {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '\n') {
          i += 1;
          line += 1;
        }
        i += 1;
      }
      continue;
    }
    fresh = false;
    if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
      while (i < s.size() && s[i] != '\n') i += 1;
      continue;
    }
    if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
      i += 2;
      while (i + 1 < s.size() && !(s[i] == '*' && s[i + 1] == '/')) {
        if (s[i] == '\n') line += 1;
        i += 1;
      }
      i += 2;
      continue;
    }
    if (c == '"' || c == '\'' || c == '`') {
      size_t start = i;
      i += 1;
      while (i < s.size() && s[i] != c) {
        if (s[i] == '\\') i += 1;
        if (i < s.size() && s[i] == '\n') line += 1;
        i += 1;
      }
      i += 1;
      out.push_back({Token::Text, s.substr(start, i - start), line});
      continue;
    }
    if (std::isdigit(static_cast<unsigned char>(c)) != 0 || (c == '.' && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1])) != 0)) {
      size_t start = i;
      while (i < s.size() && (word_char(s[i]) || s[i] == '.' || (s[i] == '\'' && i + 1 < s.size() && std::isalnum(static_cast<unsigned char>(s[i + 1])) != 0) || ((s[i] == '+' || s[i] == '-') && (s[i - 1] == 'e' || s[i - 1] == 'E') && s.compare(start, 2, "0x") != 0))) i += 1;
      out.push_back({Token::Number, s.substr(start, i - start), line});
      continue;
    }
    if (word_char(c)) {
      size_t start = i;
      while (i < s.size() && word_char(s[i])) i += 1;
      out.push_back({Token::Word, s.substr(start, i - start), line});
      continue;
    }
    static const char* const marks[] = {">>>=", "===", "!==", ">>>", "<<=", ">>=", "...", "=>", "==", "!=", "<=", ">=", "<<", ">>", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "^=", "|=", "&=", "::", "->", "??", "?."};
    std::string mark(1, c);
    for (const char* m : marks) {
      if (s.compare(i, std::char_traits<char>::length(m), m) == 0) {
        mark = m;
        break;
      }
    }
    i += mark.size();
    out.push_back({Token::Mark, mark, line});
  }
  out.push_back({Token::Done, "", line});
  return out;
}

// Why a function stays behind its interface, and what would bring it over.
struct Stay {
  std::string reason;
  std::string fix;
};

struct Param {
  std::string name;
  std::string type;
  std::string source;  // As the original spells it.
  bool writes = false;
};

struct Field {
  std::string name;
  std::string type;
};

struct TypeDecl {
  std::string name;
  std::vector<Field> fields;
  std::vector<std::string> values;  // An enum's names, in order.
  std::string file;
  int line = 0;
  std::string bad;  // Why it has no Molten shape.
};

struct Fn {
  std::string name;
  std::string file;
  int line = 0;
  bool ts = false;
  bool local = false;   // Not linkable from outside its file.
  std::vector<Param> params;
  std::string returns;
  std::string returns_source;
  size_t body_from = 0, body_to = 0;  // Token range.
  size_t file_index = 0;
  bool expression_body = false;
  bool has_body = false;
  std::string status;
  std::string reason, fix;
  std::vector<std::string> lines;  // The body, in Molten.
  std::string helpers;  // What its loops need: a type for what's carried, and a fn for one turn.
  std::set<std::string> calls;
  std::set<std::string> reads;  // The consts it reads.
  std::string scope;            // C++: the namespace it's in.
  bool loops = false;
  int checked = 0;              // Edge inputs it ran on against its source.
  std::string not_run;          // Why it didn't.
  int first_line = 0, last_line = 0;  // In the Molten file.
};

struct Const {
  std::string name, type, value;
  std::string bad;  // Why it can't be written, so what reads it stays wrapped.
  int first_line = 0, last_line = 0;
};

// --- Numbers, as the source language reads them. ---

__extension__ typedef __int128 Wide;

int width_of(const std::string& t) {
  if (t == "u8" || t == "i8") return 8;
  if (t == "u16" || t == "i16") return 16;
  if (t == "i64" || t == "u64") return 64;
  return 32;
}
bool signed_int(const std::string& t) { return t == "i8" || t == "i16" || t == "i32" || t == "i64" || t == "flexi"; }
bool narrow_int(const std::string& t) { return t == "u8" || t == "i8" || t == "u16" || t == "i16"; }

// v as a value of type t: what a C++ conversion to t gives.
Wide wrap_to(Wide v, const std::string& t) {
  int bits = width_of(t);
  Wide one = 1;
  Wide size = one << bits;
  v = ((v % size) + size) % size;
  if (signed_int(t) && v >= (one << (bits - 1))) v -= size;
  return v;
}

std::string decimal(Wide v) {
  if (v == 0) return "0";
  bool minus = v < 0;
  std::string out;
  for (; v != 0; v /= 10) {
    int digit = static_cast<int>(v % 10);
    out.insert(out.begin(), static_cast<char>('0' + (digit < 0 ? -digit : digit)));
  }
  return (minus ? "-" : "") + out;
}

// The shortest text that reads back as these bits, always a real literal.
std::string real_text(double x) {
  char buffer[64];
  for (int digits = 1; digits <= 17; digits += 1) {
    std::snprintf(buffer, sizeof buffer, "%.*g", digits, x);
    if (std::strtod(buffer, nullptr) == x) break;
  }
  std::string out = buffer;
  size_t plus = out.find('+');
  if (plus != std::string::npos) out.erase(plus, 1);
  if (out.find('e') != std::string::npos && std::fabs(x) < 1e21 && std::fabs(x) >= 1) {
    std::snprintf(buffer, sizeof buffer, "%.1f", x);
    return buffer;
  }
  if (out.find_first_of(".e") == std::string::npos) out += ".0";
  return out;
}

struct CppNumber {
  std::string why;   // Set when it can't be read.
  std::string type;  // flexi for an int, then u32, i64 or u64, or flexf for a real.
  std::string text;
  Wide whole = 0;
  bool single = false;  // A real with an f suffix.
};

// A C++ literal: type from suffix and size, on the LP64 model (long is 64 bits).
CppNumber read_cpp_number(std::string text) {
  CppNumber out;
  text.erase(std::remove(text.begin(), text.end(), '\''), text.end());
  std::transform(text.begin(), text.begin() + static_cast<long>(std::min<size_t>(text.size(), 2)), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  bool hex = text.rfind("0x", 0) == 0, binary = text.rfind("0b", 0) == 0;
  bool real = !hex && text.find_first_of(".eE") != std::string::npos;
  if (hex && text.find_first_of(".pP") != std::string::npos) {
    out.why = "it holds a hex real";
    return out;
  }
  if (real) {
    char last = text.back();
    if (last == 'f' || last == 'F') {
      out.single = true;
      text.pop_back();
    } else if (last == 'l' || last == 'L') {
      out.why = "it holds a long double";
      return out;
    }
    if (text[0] == '.') text = "0" + text;
    if (text.back() == '.') text += "0";
    out.type = "flexf";
    out.text = text;
    return out;
  }
  bool is_unsigned = false;
  int longs = 0;
  while (!text.empty() && std::strchr("uUlL", text.back()) != nullptr) {
    if (text.back() == 'u' || text.back() == 'U') is_unsigned = true;
    else longs += 1;
    text.pop_back();
  }
  int base = hex ? 16 : binary ? 2 : text.size() > 1 && text[0] == '0' ? 8 : 10;
  bool plain_decimal = base == 10;
  Wide value = 0;
  Wide most = Wide(1) << 64;
  for (size_t k = hex || binary ? 2 : 0; k < text.size(); k += 1) {
    int c = std::tolower(static_cast<unsigned char>(text[k]));
    int digit = c >= 'a' ? c - 'a' + 10 : c - '0';
    if (digit < 0 || digit >= base) {
      out.why = "it holds a number that doesn't read: `" + text + "`";
      return out;
    }
    value = value * base + digit;
    if (value >= most) {
      out.why = "a literal doesn't fit in 64 bits";
      return out;
    }
  }
  const Wide two31 = Wide(1) << 31, two32 = Wide(1) << 32, two63 = Wide(1) << 63;
  std::string type;
  if (longs == 0 && !is_unsigned && value < two31) type = "flexi";
  else if (longs == 0 && (is_unsigned || !plain_decimal) && value < two32) type = "u32";
  else if (!is_unsigned && value < two63) type = "i64";
  else if (is_unsigned || !plain_decimal) type = "u64";
  else {
    out.why = "a decimal literal doesn't fit in a long";
    return out;
  }
  out.type = type;
  out.whole = value;
  out.text = hex ? "0x" + text.substr(2) : decimal(value);
  return out;
}

// A JS number literal. False for one that isn't a number, such as a BigInt.
bool read_ts_number(std::string text, double& out) {
  text.erase(std::remove(text.begin(), text.end(), '_'), text.end());
  if (text.empty() || text.back() == 'n') return false;
  std::string head = text.substr(0, 2);
  std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  int base = head == "0x" ? 16 : head == "0b" ? 2 : head == "0o" ? 8 : 10;
  if (base == 10) {
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return *end == '\0' && !std::isinf(out);
  }
  __extension__ unsigned __int128 value = 0;
  for (size_t k = 2; k < text.size(); k += 1) {
    int c = std::tolower(static_cast<unsigned char>(text[k]));
    int digit = c >= 'a' ? c - 'a' + 10 : c - '0';
    if (digit < 0 || digit >= base || (value >> 120) != 0) return false;
    value = value * static_cast<unsigned>(base) + static_cast<unsigned>(digit);
  }
  out = static_cast<double>(value);
  return true;
}

bool float_type(const std::string& t) { return t == "f64" || t == "f32"; }
bool int_type(const std::string& t) { return t == "i8" || t == "i16" || t == "i32" || t == "i64" || t == "u8" || t == "u16" || t == "u32" || t == "u64"; }

// What a const's literal is, written so Molten reads the same value as the source's language does.
void settle_const(Const& c, bool ts) {
  bool minus = !c.value.empty() && c.value[0] == '-';
  const std::string body = c.value.substr(minus ? 1 : 0);
  if (ts) {
    double x = 0;
    if (!read_ts_number(body, x)) {
      c.bad = "it isn't a plain number";
      return;
    }
    c.value = real_text(minus ? -x : x);
    return;
  }
  CppNumber n = read_cpp_number(body);
  if (!n.why.empty()) {
    c.bad = n.why;
  } else if (n.type == "flexf") {
    if (!float_type(c.type) || (n.single && c.type == "f64")) {
      c.bad = "its literal isn't its type";
      return;
    }
    c.value = real_text(std::strtod(n.text.c_str(), nullptr) * (minus ? -1 : 1));
  } else if (int_type(c.type)) {
    Wide v = minus ? -n.whole : n.whole;
    if (n.type == "u32" || n.type == "u64") v = wrap_to(v, n.type);
    c.value = decimal(wrap_to(v, c.type));
  } else if (float_type(c.type)) {
    double x = static_cast<double>(n.whole);
    c.value = real_text(minus ? -x : x);
  } else {
    c.bad = "its literal isn't its type";
  }
}

const char* const LOOP_FIX = "Count up by one from a start to a limit that doesn't change, with no break or return inside: that's a fold.";

class Reader {
 public:
  std::vector<Fn> fns;
  std::vector<TypeDecl> types;
  std::vector<Const> consts;
  std::map<std::string, Tokens> aliases;
  std::vector<Tokens> files;

  void read(const std::string& file, const std::string& text, bool ts) {
    file_ = file;
    ts_ = ts;
    file_index_ = files.size();
    files.push_back(tokens_of(text));
    t_ = &files.back();
    i_ = 0;
    if (ts) read_ts();
    else read_cpp(false);
  }

  // A type this melt can name, or empty. Types read later count: a pass over names is done before bodies.
  std::string type_of(const Tokens& t, size_t from, size_t to, bool ts, bool* writes = nullptr) const {
    size_t i = from;
    std::string out = ts ? ts_type(t, i, to) : cpp_type(t, i, to, writes);
    return i == to ? out : "";
  }

  const TypeDecl* find_type(const std::string& name) const {
    for (const TypeDecl& d : types) {
      if (d.name == name && d.bad.empty()) return &d;
    }
    return nullptr;
  }

  bool known_type(const std::string& name) const { return find_type(name) != nullptr; }

 private:
  std::string scope_;

  const Token& at(size_t k = 0) const { return (*t_)[std::min(i_ + k, t_->size() - 1)]; }
  bool is(const std::string& text, size_t k = 0) const { return at(k).kind != Token::Text && at(k).text == text; }
  bool done() const { return at().kind == Token::Done; }

  // i_ sits on an opener: moves past its closer.
  void skip_pair() {
    int depth = 0;
    do {
      const std::string& s = at().text;
      if (at().kind == Token::Mark) {
        if (s == "{" || s == "(" || s == "[") depth += 1;
        if (s == "}" || s == ")" || s == "]") depth -= 1;
      }
      i_ += 1;
    } while (depth > 0 && !done());
  }

  void skip_to_semicolon() {
    while (!done() && !is(";")) {
      if (is("{") || is("(") || is("[")) skip_pair();
      else i_ += 1;
    }
    i_ += 1;
  }

  void skip_angles() {
    int depth = 0;
    do {
      if (is("<")) depth += 1;
      if (is(">")) depth -= 1;
      if (is(">>")) depth -= 2;
      if (is(">>>")) depth -= 3;
      i_ += 1;
    } while (depth > 0 && !done());
  }

  Fn& start_fn(const std::string& name, int line) {
    fns.emplace_back();
    Fn& f = fns.back();
    f.name = name;
    f.file = file_;
    f.line = line;
    f.ts = ts_;
    f.file_index = file_index_;
    f.scope = scope_;
    return f;
  }

  void refuse(Fn& f, const std::string& reason, const std::string& fix) {
    f.status = "refused";
    f.reason = reason;
    f.fix = fix;
  }

  // --- C++. ---

  void read_cpp(bool hidden) {
    while (!done() && !is("}")) {
      if (is("namespace")) {
        i_ += 1;
        bool anonymous = is("{");
        std::string outer = scope_;
        while (!is("{") && !done() && !is("=")) {
          if (at().kind == Token::Word && at().text != "inline") scope_ += (scope_.empty() ? "" : "::") + at().text;
          i_ += 1;
        }
        if (is("=")) {
          scope_ = outer;
          skip_to_semicolon();
          continue;
        }
        i_ += 1;
        read_cpp(hidden || anonymous);
        i_ += 1;
        scope_ = outer;
      } else if (is("using")) {
        if (at(2).text == "=") {
          std::string name = at(1).text;
          i_ += 3;
          Tokens spelled;
          while (!is(";") && !done()) {
            spelled.push_back(at());
            i_ += 1;
          }
          aliases[name] = spelled;
        }
        skip_to_semicolon();
      } else if (is("enum")) {
        read_enum();
      } else if (is("struct") || is("class")) {
        read_struct(hidden);
      } else if (is("template")) {
        i_ += 1;
        skip_angles();
        if (is("struct") || is("class")) {
          skip_to_semicolon();
          continue;
        }
        read_cpp_item(hidden, true, "");
      } else if (is(";")) {
        i_ += 1;
      } else {
        read_cpp_item(hidden, false, "");
      }
    }
  }

  void read_enum() {
    int line = at().line;
    i_ += 1;
    if (is("class") || is("struct")) i_ += 1;
    TypeDecl d;
    d.name = at().text;
    d.file = file_;
    d.line = line;
    while (!is("{") && !is(";") && !done()) i_ += 1;
    if (is(";")) {
      i_ += 1;
      return;
    }
    i_ += 1;
    while (!is("}") && !done()) {
      d.values.push_back(at().text);
      i_ += 1;
      if (is("=")) d.bad = "its names have set numbers";
      static const std::set<std::string> words = {"if", "else", "in", "and", "or", "xor", "true", "false", "self", "for", "let", "return", "type", "fn"};
      if (words.count(d.values.back()) != 0) d.bad = "`" + d.values.back() + "` is a word in Molten, and a name out is a name in";
      while (!is(",") && !is("}") && !done()) i_ += 1;
      if (is(",")) i_ += 1;
    }
    i_ += 1;
    if (is(";")) i_ += 1;
    types.push_back(std::move(d));
  }

  void read_struct(bool hidden) {
    int line = at().line;
    i_ += 1;
    std::string name = at().text;
    i_ += 1;
    while (!is("{") && !is(";") && !done()) i_ += 1;
    if (is(";")) {
      i_ += 1;
      return;
    }
    i_ += 1;
    TypeDecl d;
    d.name = name;
    d.file = file_;
    d.line = line;
    while (!is("}") && !done()) {
      if ((is("public") || is("private") || is("protected")) && is(":", 1)) {
        d.bad = "it has private state";
        i_ += 2;
      } else if (is("enum")) {
        read_enum();
      } else if (is("struct") || is("class")) {
        read_struct(hidden);
      } else if (is("using") || is("static") || is("friend")) {
        skip_to_semicolon();
      } else if (is(";")) {
        i_ += 1;
      } else {
        read_member(d, hidden);
      }
    }
    i_ += 1;
    if (is(";")) i_ += 1;
    types.push_back(std::move(d));
  }

  void read_member(TypeDecl& d, bool hidden) {
    size_t from = i_;
    int depth = 0;
    bool call = false;
    size_t end = i_;
    for (; end < t_->size(); end += 1) {
      const Token& k = (*t_)[end];
      if (k.kind != Token::Mark) continue;
      if (depth == 0 && k.text == "(") call = true;
      if (k.text == "<") depth += 1;
      if (k.text == ">" && depth > 0) depth -= 1;
      if (k.text == ">>" && depth > 0) depth -= 2;
      if (depth <= 0 && (k.text == ";" || k.text == "=" || k.text == "{")) break;
    }
    if (call) {
      read_cpp_item(hidden, false, d.name);
      return;
    }
    // type a = 1, b, c;
    Tokens spelled(t_->begin() + static_cast<long>(from), t_->begin() + static_cast<long>(end));
    int angle = 0;
    size_t comma = spelled.size();
    for (size_t k = 0; k < spelled.size(); k += 1) {
      if (spelled[k].text == "<") angle += 1;
      if (spelled[k].text == ">") angle -= 1;
      if (spelled[k].text == ">>") angle -= 2;
      if (spelled[k].text == "," && angle == 0) {
        comma = k;
        break;
      }
    }
    if (comma == 0 || spelled.empty()) {
      skip_to_semicolon();
      return;
    }
    Tokens type(spelled.begin(), spelled.begin() + static_cast<long>(comma) - 1);
    std::string first = spelled[comma - 1].text;
    fields_.push_back({d.name, first, type});
    i_ = from + comma;
    while (!done()) {
      if (is("{") || is("(") || is("[")) skip_pair();
      else if (is(",")) {
        i_ += 1;
        fields_.push_back({d.name, at().text, type});
      } else if (is(";")) {
        i_ += 1;
        break;
      } else {
        i_ += 1;
      }
    }
  }

  void read_cpp_item(bool hidden, bool templated, const std::string& owner) {
    int line = at().line;
    size_t from = i_;
    int angle = 0;
    size_t open = 0;
    while (!done()) {
      if (is("<")) angle += 1;
      if (is(">") && angle > 0) angle -= 1;
      if (is(">>") && angle > 0) angle -= 2;
      if (angle == 0 && (is("(") || is(";") || is("=") || is("{"))) break;
      if (is("operator")) {
        open = 1;
        break;
      }
      i_ += 1;
    }
    if (open == 1) {
      while (!is("{") && !is(";") && !done()) i_ += 1;
      if (is("{")) skip_pair();
      else i_ += 1;
      return;
    }
    if (!is("(")) {
      read_cpp_const(from);
      return;
    }
    size_t paren = i_;
    if (paren == from) {
      skip_to_semicolon();
      return;
    }
    std::string name = (*t_)[paren - 1].text;
    size_t head_end = paren - 1;
    std::string qualified = owner;
    if (head_end >= from + 2 && (*t_)[head_end - 1].text == "::") {
      qualified = (*t_)[head_end - 2].text;
      head_end -= 2;
    }
    skip_pair();
    size_t params_end = i_ - 1;
    while (is("const") || is("noexcept") || is("override") || is("final")) i_ += 1;
    if (is("->")) {
      while (!is("{") && !is(";") && !done()) i_ += 1;
    }
    if (is("=")) {  // = default, = delete
      skip_to_semicolon();
      return;
    }
    if (is(":")) {
      while (!is("{") && !done()) {
        if (is("(")) skip_pair();
        else i_ += 1;
      }
    }
    bool body = is("{");
    size_t body_at = i_;
    if (body) skip_pair();
    else if (is(";")) i_ += 1;
    else {
      skip_to_semicolon();
      return;
    }

    // A declaration only says what a definition elsewhere means: the definition is the one counted.
    Fn* found = nullptr;
    for (Fn& f : fns) {
      if (f.name == name && f.file_index != file_index_ && !f.has_body) found = &f;
    }
    if (found == nullptr && !body) found = &start_fn(name, line);
    if (found != nullptr && body) {
      found->file = file_;
      found->file_index = file_index_;
      found->line = line;
    }
    bool overload = false;
    if (found == nullptr) {
      for (Fn& f : fns) {
        if (f.name == name && f.has_body && qualified.empty()) {
          overload = true;
          if (f.status.empty()) refuse(f, "two functions share this name", "Give one its own name: a Molten name is one fn.");
        }
      }
      found = &start_fn(name, line);
    }
    Fn& f = *found;
    f.has_body = f.has_body || body;
    f.local = hidden;
    if (body) {
      f.body_from = body_at + 1;
      f.body_to = i_ - 1;
    }
    if (overload) refuse(f, "two functions share this name", "Give one its own name: a Molten name is one fn.");
    f.params.clear();
    pending_.push_back({fns.size() - 1 - static_cast<size_t>(&fns.back() - &f), file_index_, from, head_end, paren + 1, params_end, templated, qualified});
  }

  void read_cpp_const(size_t from) {
    bool is_const = false;
    for (size_t k = from; k < i_; k += 1) is_const = is_const || (*t_)[k].text == "const" || (*t_)[k].text == "constexpr";
    size_t name_end = i_;
    if (!is("=") || !is_const || name_end == from) {
      skip_to_semicolon();
      return;
    }
    Const c;
    c.name = (*t_)[name_end - 1].text;
    Tokens type(t_->begin() + static_cast<long>(from), t_->begin() + static_cast<long>(name_end) - 1);
    Tokens clean;
    for (const Token& k : type) {
      if (k.text != "inline" && k.text != "static") clean.push_back(k);
    }
    i_ += 1;
    std::string value;
    if (is("-")) {
      value = "-";
      i_ += 1;
    }
    // std::numeric_limits<double>::infinity() is a word in Molten.
    if (is("std") && is("numeric_limits", 2) && is("double", 4)) {
      const std::string& what = at(7).text;
      if (what == "infinity" || what == "quiet_NaN") {
        c.type = "f64";
        c.value = what == "infinity" ? "inf" : "nan";
        consts.push_back(c);
      }
      skip_to_semicolon();
      return;
    }
    if (at().kind == Token::Number && is(";", 1)) {
      value += at().text;
      clean.push_back({Token::Done, "", 0});
      size_t k = 0;
      c.type = cpp_type(clean, k, clean.size() - 1, nullptr);
      c.value = value;
      if (!c.type.empty()) {
        settle_const(c, false);
        consts.push_back(c);
      }
    }
    skip_to_semicolon();
  }

  // --- TypeScript. ---

  void read_ts() {
    while (!done()) {
      bool exported = false;
      while (is("export") || is("declare") || is("default") || is("async")) {
        exported = exported || is("export");
        i_ += 1;
      }
      if (is("import")) {
        skip_to_semicolon();
      } else if (is("type")) {
        read_ts_alias();
      } else if (is("interface")) {
        read_interface();
      } else if (is("function")) {
        read_ts_function(exported);
      } else if (is("const") || is("let")) {
        read_ts_const(exported);
      } else if (is("class")) {
        read_ts_class();
      } else if (is("{") || is("(") || is("[")) {
        skip_pair();
      } else {
        i_ += 1;
      }
    }
  }

  void read_ts_alias() {
    std::string name = at(1).text;
    i_ += 2;
    if (is("<")) skip_angles();
    i_ += 1;
    Tokens spelled;
    int depth = 0;
    while (!done() && !(is(";") && depth == 0)) {
      if (is("{") || is("(") || is("[")) depth += 1;
      if (is("}") || is(")") || is("]")) depth -= 1;
      spelled.push_back(at());
      i_ += 1;
    }
    i_ += 1;
    aliases[name] = spelled;
  }

  void read_interface() {
    int line = at().line;
    std::string name = at(1).text;
    i_ += 2;
    TypeDecl d;
    d.name = name;
    d.file = file_;
    d.line = line;
    if (is("<")) {
      d.bad = "it's generic";
      skip_angles();
    }
    while (!is("{") && !done()) {
      if (is("extends")) d.bad = "it extends another";
      i_ += 1;
    }
    i_ += 1;
    while (!is("}") && !done()) {
      if (is("readonly")) i_ += 1;
      std::string field = at().text;
      i_ += 1;
      if (is("?")) {
        d.bad = "`" + field + "` is optional";
        i_ += 1;
      }
      if (is("(")) {
        d.bad = "it holds functions";
        skip_pair();
      }
      if (is(":")) i_ += 1;
      Tokens type;
      int depth = 0;
      while (!done() && !(depth == 0 && (is(";") || is("}") || is(",")))) {
        if (is("{") || is("(") || is("[") || is("<")) depth += 1;
        if (is("}") || is(")") || is("]") || is(">")) depth -= 1;
        if (is("=>")) d.bad = "it holds functions";
        type.push_back(at());
        i_ += 1;
      }
      if (is(";") || is(",")) i_ += 1;
      fields_.push_back({name, field, type});
    }
    i_ += 1;
    types.push_back(std::move(d));
  }

  void read_ts_params(Fn& f, size_t from, size_t to) {
    size_t k = from;
    while (k < to) {
      Param p;
      const Token& first = (*t_)[k];
      if (first.text == "{" || first.text == "[" || first.text == "...") {
        refuse(f, "an argument is unpacked or left open", "Name each argument with a type.");
        return;
      }
      p.name = first.text;
      k += 1;
      size_t type_from = 0, type_to = 0;
      if ((*t_)[k].text == "?" && k < to) {
        refuse(f, "`" + p.name + "` is optional", "Give it a default or pass it always.");
        return;
      }
      if (k < to && (*t_)[k].text == ":") {
        k += 1;
        type_from = k;
        int depth = 0;
        while (k < to && !(depth == 0 && ((*t_)[k].text == "," || (*t_)[k].text == "="))) {
          const std::string& s = (*t_)[k].text;
          if (s == "<" || s == "(" || s == "[" || s == "{") depth += 1;
          if (s == ">" || s == ")" || s == "]" || s == "}") depth -= 1;
          k += 1;
        }
        type_to = k;
      }
      bool number_default = false;
      if (k < to && (*t_)[k].text == "=") {
        k += 1;
        number_default = (*t_)[k].kind == Token::Number || (*t_)[k].text == "-";
        int depth = 0;
        while (k < to && !(depth == 0 && (*t_)[k].text == ",")) {
          const std::string& s = (*t_)[k].text;
          if (s == "(" || s == "[" || s == "{") depth += 1;
          if (s == ")" || s == "]" || s == "}") depth -= 1;
          k += 1;
        }
      }
      if (k < to) k += 1;
      f.params.push_back(p);
      f.params.back().source = type_to > type_from ? spell(type_from, type_to) : (number_default ? "number" : "");
      pending_ts_.push_back({fns.size() - 1, f.params.size() - 1, file_index_, type_from, type_to, number_default});
    }
  }

  std::string spell(size_t from, size_t to) const {
    std::string out;
    for (size_t k = from; k < to; k += 1) out += (k > from ? " " : "") + (*t_)[k].text;
    return out;
  }

  void read_ts_tail(Fn& f) {
    // i_ sits after the parameters.
    size_t type_from = 0, type_to = 0;
    if (is(":")) {
      i_ += 1;
      type_from = i_;
      if (is("{")) {
        skip_pair();
      } else {
        int depth = 0;
        while (!done() && !(depth == 0 && (is("{") || is("=>") || is(";")))) {
          if (is("<") || is("(") || is("[")) depth += 1;
          if (is(">") || is(")") || is("]")) depth -= 1;
          i_ += 1;
        }
      }
      type_to = i_;
    }
    if (type_to > type_from) {
      f.returns_source = spell(type_from, type_to);
      pending_returns_.push_back({fns.size() - 1, file_index_, type_from, type_to});
    }
  }

  void read_ts_function(bool exported) {
    int line = at().line;
    i_ += 1;
    bool generator = is("*");
    if (generator) i_ += 1;
    Fn& f = start_fn(at().text, line);
    f.local = !exported;
    i_ += 1;
    bool generic = is("<");
    if (generic) skip_angles();
    size_t open = i_;
    skip_pair();
    size_t close = i_ - 1;
    read_ts_params(f, open + 1, close);
    read_ts_tail(f);
    if (is("{")) {
      f.has_body = true;
      f.body_from = i_ + 1;
      skip_pair();
      f.body_to = i_ - 1;
    }
    if (generator) refuse(f, "it's a generator: it stops part way and picks up again", "Molten has no coroutines: split the work into a kind with a rule that does a slice a tick.");
    if (generic) refuse(f, "it's generic", "Write it once for each type it takes.");
  }

  void read_ts_const(bool exported) {
    int line = at().line;
    i_ += 1;
    if (is("{") || is("[")) {
      skip_to_semicolon();
      return;
    }
    std::string name = at().text;
    i_ += 1;
    if (is(":")) {
      skip_to_semicolon();
      return;
    }
    if (!is("=")) {
      skip_to_semicolon();
      return;
    }
    i_ += 1;
    bool arrow = false;
    if (is("(")) {
      size_t mark = i_;
      skip_pair();
      arrow = is("=>") || is(":");
      i_ = mark;
    } else if (is("<")) {
      Fn& f = start_fn(name, line);
      f.local = !exported;
      refuse(f, "it's generic", "Write it once for each type it takes.");
      skip_to_semicolon();
      return;
    }
    if (!arrow) {
      std::string value;
      if (is("-")) {
        value = "-";
        i_ += 1;
      }
      if (at().kind == Token::Number && is(";", 1)) {
        Const c;
        c.name = name;
        c.type = "f64";
        c.value = value + at().text;
        settle_const(c, true);
        consts.push_back(c);
      }
      skip_to_semicolon();
      return;
    }
    Fn& f = start_fn(name, line);
    f.local = !exported;
    size_t open = i_;
    skip_pair();
    size_t close = i_ - 1;
    read_ts_params(f, open + 1, close);
    read_ts_tail(f);
    if (!is("=>")) {
      skip_to_semicolon();
      return;
    }
    i_ += 1;
    f.has_body = true;
    if (is("{")) {
      f.body_from = i_ + 1;
      skip_pair();
      f.body_to = i_ - 1;
      if (is(";")) i_ += 1;
    } else {
      f.expression_body = true;
      f.body_from = i_;
      skip_to_semicolon();
      f.body_to = i_ - 1;
    }
  }

  void read_ts_class() {
    std::string name = at(1).text;
    while (!is("{") && !done()) i_ += 1;
    i_ += 1;
    while (!is("}") && !done()) {
      if (at().kind == Token::Word && is("(", 1) && !is("constructor")) {
        Fn& f = start_fn(name + "." + at().text, at().line);
        refuse(f, "it's a method of a class with state", "Make the class a type and this a fn that takes it.");
        i_ += 1;
      } else if (is("{") || is("(") || is("[")) {
        skip_pair();
      } else {
        i_ += 1;
      }
    }
    i_ += 1;
  }

  // --- Types. ---

  std::string cpp_type(const Tokens& t, size_t& i, size_t to, bool* writes) const {
    while (i < to && (t[i].text == "const" || t[i].text == "volatile" || t[i].text == "constexpr")) i += 1;
    if (i >= to) return "";
    std::string name = t[i].text;
    i += 1;
    while (i + 1 < to && t[i].text == "::") {
      name = t[i + 1].text == "" ? name : t[i + 1].text;
      i += 2;
    }
    static const std::set<std::string> specifiers = {"unsigned", "signed", "short", "long", "int", "char"};
    if (specifiers.count(name) != 0) {  // The words come in any order, and `long` is 64 bits on the LP64 model.
      int longs = 0;
      bool is_unsigned = false, is_signed = false, is_short = false, is_char = false;
      for (i -= 1; i < to && specifiers.count(t[i].text) != 0; i += 1) {
        const std::string& w = t[i].text;
        is_unsigned = is_unsigned || w == "unsigned";
        is_signed = is_signed || w == "signed";
        is_short = is_short || w == "short";
        is_char = is_char || w == "char";
        longs += w == "long";
      }
      if (longs == 1 && i < to && t[i].text == "double") return "";  // long double has no shape here.
      if (is_char) name = is_unsigned ? "uint8_t" : "int8_t";  // A plain char is signed on the platforms this reads.
      else if (is_short) name = is_unsigned ? "uint16_t" : "int16_t";
      else if (longs > 0) name = is_unsigned ? "uint64_t" : "int64_t";
      else name = is_unsigned ? "uint32_t" : "int32_t";
    }
    std::string out;
    static const std::map<std::string, std::string> plain = {{"double", "f64"}, {"float", "f32"}, {"int", "i32"}, {"bool", "bool"}, {"uint32_t", "u32"}, {"int32_t", "i32"}, {"uint8_t", "u8"}, {"int8_t", "i8"}, {"uint16_t", "u16"}, {"int16_t", "i16"}, {"int64_t", "i64"}, {"uint64_t", "u64"}, {"size_t", "u64"}, {"string", "text"}, {"string_view", "text"}};
    auto found = plain.find(name);
    if (found != plain.end()) {
      out = found->second;
    } else if (name == "vector" || name == "span" || name == "optional") {
      if (i >= to || t[i].text != "<") return "";
      i += 1;
      std::string inner = cpp_type(t, i, to, nullptr);
      if (inner.empty() || i >= to) return "";
      if (t[i].text == ">") i += 1;
      else if (t[i].text == ">>") const_cast<Tokens&>(t)[i].text = ">";
      else return "";
      out = name == "optional" ? inner + "?" : "[" + inner + "]";
    } else if (name == "array") {
      if (i >= to || t[i].text != "<") return "";
      i += 1;
      std::string inner = cpp_type(t, i, to, nullptr);
      if (inner.empty() || i + 1 >= to || t[i].text != "," || t[i + 1].kind != Token::Number) return "";
      out = "[" + inner + "; " + t[i + 1].text + "]";
      i += 2;
      if (i < to && t[i].text == ">") i += 1;
      else if (i < to && t[i].text == ">>") const_cast<Tokens&>(t)[i].text = ">";
      else return "";
    } else {
      auto alias = aliases.find(name);
      if (alias != aliases.end()) {
        Tokens spelled = alias->second;
        size_t k = 0;
        out = cpp_type(spelled, k, spelled.size(), nullptr);
        if (k != spelled.size()) out.clear();
      } else if (known_type(name)) {
        out = name;
      }
    }
    if (out.empty()) return "";
    if (i < to && t[i].text == "&") {
      bool read_only = false;
      for (size_t k = i; k-- > 0;) {
        if (t[k].kind == Token::Mark && (t[k].text == "(" || t[k].text == ",")) break;
        if (t[k].text == "const") read_only = true;
      }
      if (!read_only && writes != nullptr) *writes = true;
      i += 1;
    }
    return out;
  }

  std::string ts_type(const Tokens& t, size_t& i, size_t to) const {
    while (i < to && t[i].text == "readonly") i += 1;
    if (i >= to) return "";
    std::string out;
    const std::string name = t[i].text;
    if (name == "[") {
      i += 1;
      std::vector<std::string> items;
      while (i < to && t[i].text != "]") {
        items.push_back(ts_type(t, i, to));
        if (i < to && t[i].text == ",") i += 1;
      }
      i += 1;
      if (items.empty() || items[0].empty()) return "";
      for (const std::string& s : items) {
        if (s != items[0]) return "";
      }
      out = "[" + items[0] + "; " + std::to_string(items.size()) + "]";
    } else {
      i += 1;
      static const std::map<std::string, std::string> plain = {{"number", "f64"}, {"boolean", "bool"}, {"string", "text"}, {"Float64Array", "[f64]"}, {"Float32Array", "[f32]"}, {"Uint8Array", "[u8]"}, {"Int32Array", "[i32]"}, {"Uint32Array", "[u32]"}};
      auto found = plain.find(name);
      if (found != plain.end()) {
        out = found->second;
      } else if ((name == "ArrayLike" || name == "ReadonlyArray" || name == "Array") && i < to && t[i].text == "<") {
        i += 1;
        std::string inner = ts_type(t, i, to);
        if (inner.empty() || i >= to || t[i].text != ">") return "";
        i += 1;
        out = "[" + inner + "]";
      } else {
        auto alias = aliases.find(name);
        if (alias != aliases.end()) {
          const Tokens& spelled = alias->second;
          size_t k = 0;
          out = ts_type(spelled, k, spelled.size());
          if (k != spelled.size()) out.clear();
        } else if (known_type(name)) {
          out = name;
        }
      }
    }
    if (out.empty()) return "";
    while (i + 1 < to && t[i].text == "[" && t[i + 1].text == "]") {
      out = "[" + out + "]";
      i += 2;
    }
    return out;
  }

 public:
  // Types can come after the functions that name them, so these wait until every file is read.
  void settle() {
    // Types, until nothing changes: a field may name a type read later.
    for (int pass = 0; pass < 4; pass += 1) {
      for (TypeDecl& d : types) {
        if (!d.bad.empty() || !d.values.empty()) continue;
        std::vector<Field> fields;
        bool ok = true;
        for (const PendingField& p : fields_) {
          if (p.owner != d.name) continue;
          Tokens t = p.type;
          bool ts = d.file.size() > 3 && d.file.compare(d.file.size() - 3, 3, ".ts") == 0;
          std::string type = type_of(t, 0, t.size(), ts);
          if (type.empty()) ok = false;
          fields.push_back({p.name, type});
        }
        if (fields.empty()) ok = false;
        d.fields = ok ? fields : std::vector<Field>{};
      }
    }
    for (TypeDecl& d : types) {
      if (d.fields.empty() && d.values.empty() && d.bad.empty()) d.bad = "a field has no Molten type";
    }
    for (const PendingCpp& p : pending_) settle_cpp(p);
    for (const PendingTs& p : pending_ts_) {
      Fn& f = fns[p.fn];
      if (!f.status.empty()) continue;
      const Tokens& t = files[p.file];
      std::string type = p.type_from == p.type_to ? (p.number_default ? "f64" : "") : type_of(t, p.type_from, p.type_to, true);
      if (type.empty()) refuse(f, "`" + f.params[p.param].name + "` has the type `" + f.params[p.param].source + "`, which Molten has no shape for", "Give it a plain type: numbers, a typed array, a tuple or a plain interface.");
      else f.params[p.param].type = type;
    }
    for (const PendingReturn& p : pending_returns_) {
      Fn& f = fns[p.fn];
      if (!f.status.empty() || f.returns_source == "void") continue;
      f.returns = type_of(files[p.file], p.from, p.to, true);
      if (f.returns.empty()) refuse(f, "it returns `" + f.returns_source + "`, which Molten has no shape for", "Return a plain type: a number, a typed array, a tuple or a plain interface.");
    }
    for (Fn& f : fns) {
      if (!f.ts || !f.status.empty()) continue;
      if (f.returns_source.empty()) refuse(f, "it doesn't say what it returns", "Write the return type.");
      else if (f.returns_source == "void") refuse(f, "it returns nothing, so all it does is change something", "A fn is pure: return the new value.");
    }
  }

 private:
  struct PendingCpp {
    size_t fn, file, head_from, head_to, params_from, params_to;
    bool templated;
    std::string qualified;
  };
  struct PendingTs {
    size_t fn, param, file, type_from, type_to;
    bool number_default;
  };
  struct PendingReturn {
    size_t fn, file, from, to;
  };
  struct PendingField {
    std::string owner, name;
    Tokens type;
  };

  void settle_cpp(const PendingCpp& p) {
    Fn& f = fns[p.fn];
    if (!f.status.empty()) return;
    const Tokens& t = files[p.file];
    f.params.clear();  // A definition says what its declaration said, with the names that are used.
    if (p.templated) {
      refuse(f, "it's a template", "Write it once for each type it takes.");
      return;
    }
    if (!p.qualified.empty()) {
      f.name = p.qualified + "." + f.name;
      refuse(f, "it's a method", "Make it a fn that takes the struct.");
      return;
    }
    size_t from = p.head_from;
    while (from < p.head_to && (t[from].text == "inline" || t[from].text == "static" || t[from].text == "constexpr" || t[from].text == "extern")) {
      if (t[from].text == "static") f.local = true;
      from += 1;
    }
    std::string source;
    for (size_t k = from; k < p.head_to; k += 1) source += t[k].text + " ";
    if (!source.empty()) source.pop_back();
    f.returns_source = source;
    bool void_return = source == "void";
    if (source.empty()) {
      refuse(f, "it's a constructor", "Build the struct in a fn that returns it.");
      return;
    }
    if (!void_return) {
      f.returns = type_of(t, from, p.head_to, false);
      if (f.returns.empty()) {
        refuse(f, "it returns `" + source + "`, which Molten has no shape for", "Return a plain type: a number, a list, an array or a plain struct.");
        return;
      }
    }
    // Parameters: split on top-level commas.
    size_t k = p.params_from;
    while (k < p.params_to) {
      size_t start = k;
      int depth = 0, angle = 0;
      size_t equal = 0;
      while (k < p.params_to) {
        const std::string& s = t[k].text;
        if (s == "(" || s == "{" || s == "[") depth += 1;
        if (s == ")" || s == "}" || s == "]") depth -= 1;
        if (s == "<") angle += 1;
        if (s == ">") angle -= 1;
        if (s == ">>") angle -= 2;
        if (s == "," && depth == 0 && angle == 0) break;
        if (s == "=" && depth == 0 && angle == 0 && equal == 0) equal = k;
        k += 1;
      }
      size_t end = equal != 0 ? equal : k;
      if (k < p.params_to) k += 1;
      if (end == start) continue;
      Param q;
      q.name = t[end - 1].text;
      for (size_t n = start; n + 1 < end; n += 1) q.source += t[n].text + " ";
      if (!q.source.empty()) q.source.pop_back();
      q.type = type_of(t, start, end - 1, false, &q.writes);
      if (q.type.empty()) {
        refuse(f, "`" + q.name + "` has the type `" + q.source + "`, which Molten has no shape for", "Give it a plain type: numbers, a span, an array or a plain struct.");
        return;
      }
      f.params.push_back(q);
    }
    if (void_return) refuse(f, "it returns nothing, so all it does is change something", "A fn is pure: return the new value.");
  }

  const Tokens* t_ = nullptr;
  size_t i_ = 0;
  std::string file_;
  bool ts_ = false;
  size_t file_index_ = 0;
  std::vector<PendingCpp> pending_;
  std::vector<PendingTs> pending_ts_;
  std::vector<PendingReturn> pending_returns_;
  std::vector<PendingField> fields_;
};

// --- Bodies. ---

struct Val {
  std::string text;
  std::string type;  // A Molten type, or flexi and flexf for a bare literal.
  int prec = 100;
  bool known = false;  // A literal, with its value: `whole` in C++, `real` in JS.
  Wide whole = 0;
  double real = 0;
  std::string count = {};  // An i32 that says the same thing, for a list's length in JS.
  bool spelled = false;  // Text with its own quotes, which a join can run into the next piece.
};

constexpr int kIf = 0, kOr = 10, kAnd = 20, kCompare = 30, kBits = 45, kAdd = 70, kMul = 80, kUnary = 90;

bool is_float(const std::string& t) { return t == "f64" || t == "f32" || t == "flexf"; }
bool is_int(const std::string& t) { return int_type(t) || t == "flexi"; }
bool is_number(const std::string& t) { return is_float(t) || is_int(t); }
int rank(const std::string& t) {
  static const std::map<std::string, int> ranks = {{"u8", 1}, {"i8", 1}, {"u16", 1}, {"i16", 1}, {"flexi", 0}, {"i32", 2}, {"u32", 3}, {"i64", 4}, {"u64", 5}, {"flexf", 6}, {"f32", 6}, {"f64", 7}};
  return ranks.at(t);
}

class Body {
 public:
  Body(Fn& f, const Reader& reader, const std::map<std::string, const Fn*>& all, const Tokens& t) : f_(f), r_(reader), all_(all), t_(t) {}

  void run() {
    for (const Param& p : f_.params) {
      if (p.writes) throw Stay{"it writes through `" + p.name + "`", "A fn is pure: return the new value."};
      names_[p.name] = {p.name, p.type};
      seen_.insert(p.name);
    }
    i_ = f_.body_from;
    if (f_.expression_body) {
      Val v = ternary();
      if (i_ != f_.body_to) throw Stay{"part of it doesn't read as Molten", "Split the line into plain steps."};
      lines_.push_back(indent() + "return " + as(v, f_.returns).text);
    } else {
      while (i_ < f_.body_to) statement();
    }
    f_.lines = lines_;
  }

 private:
  struct Name {
    std::string text;
    std::string type;
  };

  const Token& at(size_t k = 0) const { return t_[std::min(i_ + k, t_.size() - 1)]; }
  bool is(const std::string& s, size_t k = 0) const { return at(k).kind != Token::Text && at(k).text == s; }
  bool accept(const std::string& s) {
    if (!is(s)) return false;
    i_ += 1;
    return true;
  }
  void need(const std::string& s) {
    if (!accept(s)) throw Stay{"part of it doesn't read as Molten: `" + at().text + "` where `" + s + "` belongs", "Split the line into plain steps."};
  }
  std::string indent() const { return std::string(static_cast<size_t>(depth_) * 2, ' '); }

  Val cast(const Val& v, const std::string& to) { return {to + "(" + v.text + ")", to, 100}; }

  Val whole_literal(Wide value, const std::string& type, std::string text = "") const {
    Val out{text.empty() ? decimal(value) : text, type, value < 0 ? kUnary : 100};
    out.known = true;
    out.whole = value;
    return out;
  }

  // A JS literal. A whole one that fits stays free to index a list; each other one is plainly an f64.
  Val real_literal(double x) const {
    if (!std::isfinite(x)) throw Stay{"a literal sum leaves the numbers Molten can write", "Name the value in the source."};
    bool whole = x == std::floor(x) && std::fabs(x) < 2147483648.0 && !(x == 0 && std::signbit(x));
    Val out{whole ? std::to_string(static_cast<long long>(x)) : real_text(x), whole ? "flexi" : "flexf", std::signbit(x) ? kUnary : 100};
    out.known = true;
    out.real = x;
    return out;
  }

  // C++ promotes anything narrower than an int before it does maths with it.
  Val promote(const Val& v) { return narrow_int(v.type) ? as(v, "i32") : v; }

  // v as a `want`, with the same result C++ or JS gives it.
  Val as(const Val& v, const std::string& want) {
    if (v.type == want || want.empty()) return v;
    if (v.known && !f_.ts && is_int(v.type) && is_number(want)) {
      if (is_int(want)) {
        Wide value = wrap_to(v.whole, want);
        return whole_literal(value, want, value == v.whole ? v.text : "");
      }
      if (want == "f32") return {real_text(static_cast<float>(v.whole)), want, v.whole < 0 ? kUnary : 100};
      if (v.type != "flexi") return {real_text(static_cast<double>(v.whole)), want, v.whole < 0 ? kUnary : 100};
      return {decimal(v.whole), want, v.prec};
    }
    if (v.type == "flexi" && is_number(want)) return {v.text, want, v.prec};
    if (v.type == "flexf" && is_float(want)) {
      if (want == "f32") throw Stay{"a literal narrows to f32", "Write the literal as f32 in the source."};
      return {v.text, want, v.prec};
    }
    if (is_number(v.type) && is_number(want)) {
      if (is_float(v.type) && is_int(want)) throw Stay{"a number narrows to an integer with no cast", "Cast it in the source."};
      return cast(v, want);
    }
    if (!want.empty() && want.back() == '?' && v.type == want.substr(0, want.size() - 1)) return {v.text, want, v.prec};
    throw Stay{"a " + v.type + " stands where a " + want + " belongs", "Convert it in the source."};
  }

  // The usual arithmetic conversions.
  std::string joined(const std::string& a, const std::string& b) const {
    if (a == b) return a;
    if (a == "flexf" && b == "f32") return "f64";  // 0.5 is a double, and float op double is a double.
    if (b == "flexf" && a == "f32") return "f64";
    if (a == "flexf") return is_float(b) ? b : "f64";
    if (b == "flexf") return is_float(a) ? a : "f64";
    return rank(a) >= rank(b) ? a : b;
  }

  static std::string wrap(const Val& v, int parent, bool right) {
    bool bits = v.prec > kCompare && v.prec < kAdd;
    bool parent_bits = parent > kCompare && parent < kAdd;
    if (v.prec < parent || (right && v.prec == parent) || bits || (parent_bits && v.prec < 100)) return "(" + v.text + ")";
    return v.text;
  }

  Val binary(const std::string& op, Val a, Val b, int prec) {
    if (!is_number(a.type) || !is_number(b.type)) throw Stay{"`" + op + "` works on " + a.type + " and " + b.type, "Convert it in the source."};
    a = promote(a);
    b = promote(b);
    a = js_number(a);  // A JS sum is on doubles, whatever `| 0` made its sides.
    b = js_number(b);
    if (f_.ts && a.known && b.known) {  // JS does literal maths in f64, so it's done here, not left to an integer.
      return real_literal(op == "+" ? a.real + b.real : op == "-" ? a.real - b.real : op == "*" ? a.real * b.real : a.real / b.real);
    }
    std::string type = joined(a.type, b.type);
    if (a.known && b.known && is_int(a.type) && is_int(b.type) && op != "/") return folded(op, a, b, type);
    if (type == "flexi" || type == "flexf") {
      if (op == "/" && type == "flexi") throw Stay{"integers divide and truncate", "Molten's / is real division: use floor."};
      return {wrap(a, prec, false) + " " + op + " " + wrap(b, prec, true), type, prec};
    }
    if (op == "/" && is_int(type)) throw Stay{"integers divide and truncate", "Molten's / is real division: use floor."};
    a = as(a, type);
    b = as(b, type);
    return {wrap(a, prec, false) + " " + op + " " + wrap(b, prec, true), type, prec};
  }

  // Two C++ whole literals: an int that overflows has no meaning to keep, and an unsigned wraps.
  Val folded(const std::string& op, const Val& a, const Val& b, const std::string& type) {
    __extension__ typedef unsigned __int128 Bare;
    Wide x = wrap_to(a.whole, type), y = wrap_to(b.whole, type), r = 0;
    if (op == "+") r = x + y;
    else if (op == "-") r = x - y;
    else if (op == "*") r = static_cast<Wide>(static_cast<Bare>(x) * static_cast<Bare>(y));
    else if (op == "&") r = x & y;
    else if (op == "|") r = x | y;
    else r = x ^ y;
    if (signed_int(type) && wrap_to(r, type) != r) throw Stay{"a sum of literals overflows", "Name the value in the source."};
    return whole_literal(wrap_to(r, type), type);
  }

  Val js_number(const Val& v) { return f_.ts && int_type(v.type) ? as(v, "f64") : v; }

  Val js_word(Wide value, const std::string& type) const {
    Val out = whole_literal(value, type);
    out.real = static_cast<double>(value);
    return out;
  }

  // What JS's ToInt32 and ToUint32 do to a value. Reals are cut toward zero and wrap, and NaN and infinity give 0.
  Val js_int32(const Val& v) {
    if (v.known) {
      if (!std::isfinite(v.real)) return js_word(0, "i32");
      return js_word(wrap_to(static_cast<Wide>(std::fmod(std::trunc(v.real), 4294967296.0)), "i32"), "i32");
    }
    if (v.type == "i32") return v;
    if (whole_.count(v.text) != 0) return {whole_.at(v.text), "i32", 100};
    return {"i32(" + v.text + (is_float(v.type) ? ", trunc)" : ", wrap)"), "i32", 100};
  }
  Val js_uint32(const Val& v) {
    if (v.type == "u32") return v;
    Val whole = js_int32(v);
    if (whole.known) return js_word(wrap_to(whole.whole, "u32"), "u32");
    return {"u32(" + whole.text + ", wrap)", "u32", 100};
  }

  Val js_bits(const std::string& op, const std::string& out, const Val& a, const Val& b, int prec) {
    if (!is_number(a.type) || !is_number(b.type)) throw Stay{"`" + op + "` works on " + a.type + " and " + b.type, "Convert it in the source."};
    if (op == "<<" || op == ">>" || op == ">>>") {
      Val x = op == ">>>" ? js_uint32(a) : js_int32(a), n = js_int32(b);
      if (n.known) {
        Wide count = n.whole & 31;
        if (x.known) return js_word(wrap_to(op == "<<" ? x.whole * (Wide(1) << count) : x.whole >> count, x.type), x.type);
        if (count == 0) return x;
        return {x.type + "(" + wrap(x, 60, false) + " " + (op == ">>>" ? ">>" : op) + " " + decimal(count) + ", wrap)", x.type, 100};
      }
      if (x.known) x = cast(x, x.type);
      return {x.type + "(" + wrap(x, 60, false) + " " + (op == ">>>" ? ">>" : op) + " (" + wrap(n, 50, false) + " & 31), wrap)", x.type, 100};
    }
    Val x = js_int32(a), y = js_int32(b);
    if (x.known && y.known) return js_word(folded(op, x, y, "i32").whole, "i32");
    if (op == "|" && y.known && y.whole == 0) return x;
    if (op == "|" && x.known && x.whole == 0) return y;
    return {wrap(x, prec, false) + " " + out + " " + wrap(y, prec, true), "i32", prec};
  }

  Val bits(const std::string& op, const std::string& out, Val a, Val b, int prec) {
    if (f_.ts) return js_bits(op, out, a, b, prec);
    if (!is_int(a.type) || !is_int(b.type)) throw Stay{"`" + op + "` needs integers", "Convert it in the source."};
    bool shift = op == "<<" || op == ">>";
    if (shift) {
      bool small = narrow_int(a.type) || a.known;  // Promoted or literal: its sign is plain, so an i32 shift gives C++'s answer.
      a = promote(a);
      if (a.known && b.known) {
        const std::string type = a.type;
        if (b.whole < 0 || b.whole >= width_of(type)) throw Stay{"a literal is shifted past its width", "Keep the count inside the type."};
        int count = static_cast<int>(b.whole);
        return whole_literal(wrap_to(op == "<<" ? a.whole * (Wide(1) << count) : a.whole >> count, type), type);
      }
      if (a.known) a = cast(a, a.type == "flexi" ? "i32" : a.type);
      if (!small && (a.type == "i32" || a.type == "i64")) throw Stay{"a signed value is shifted", "Shift a u32."};
      return {wrap(a, prec, false) + " " + out + " " + wrap(b, prec, true), a.type, prec};
    }
    a = promote(a);
    b = promote(b);
    std::string type = joined(a.type, b.type);
    if (a.known && b.known) return folded(op, a, b, type);
    return {wrap(as(a, type), prec, false) + " " + out + " " + wrap(as(b, type), prec, true), type, prec};
  }

  Val ternary() {
    Val c = logical_or();
    if (is("??")) throw Stay{"it reads a value that may not be there", "Use an optional and check it."};
    if (!accept("?")) return c;
    if (c.type != "bool") throw Stay{"a " + c.type + " is read as true or false", "Compare it with something."};
    Val a = ternary();
    need(":");
    Val b = ternary();
    if (a.type != b.type && is_number(a.type) && is_number(b.type)) {
      a = js_number(promote(a));
      b = js_number(promote(b));
    }
    std::string type = a.type == b.type ? a.type : (is_number(a.type) && is_number(b.type) ? joined(a.type, b.type) : "");
    if (type.empty()) throw Stay{"the two sides of a ?: differ", "Make them one type."};
    if (type == "flexi" || type == "flexf") {
      type = f_.ts || type == "flexf" ? "f64" : "i32";
    }
    a = as(a, type);
    b = as(b, type);
    return {"if " + c.text + " { " + a.text + " } else { " + b.text + " }", type, kIf};
  }

  Val logical_or() {
    Val a = logical_and();
    while (is("||")) {
      i_ += 1;
      Val b = logical_and();
      a = logic("or", a, b, kOr);
    }
    return a;
  }

  Val logical_and() {
    Val a = bit_or();
    while (is("&&")) {
      i_ += 1;
      Val b = bit_or();
      a = logic("and", a, b, kAnd);
    }
    return a;
  }

  Val logic(const std::string& op, const Val& a, const Val& b, int prec) {
    if (a.type != "bool" || b.type != "bool") throw Stay{"a value is read as true or false", "Compare it with something."};
    return {wrap(a, prec, false) + " " + op + " " + wrap(b, prec, true), "bool", prec};
  }

  Val bit_or() {
    Val a = bit_xor();
    while (is("|") ) {
      i_ += 1;
      a = bits("|", "|", a, bit_xor(), 40);
    }
    return a;
  }

  Val bit_xor() {
    Val a = bit_and();
    while (is("^")) {
      i_ += 1;
      a = bits("^", "xor", a, bit_and(), kBits);
    }
    return a;
  }

  Val bit_and() {
    Val a = equality();
    while (is("&")) {
      i_ += 1;
      a = bits("&", "&", a, equality(), 50);
    }
    return a;
  }

  Val equality() {
    Val a = relation();
    while (is("==") || is("!=") || is("===") || is("!==")) {
      std::string op = at().text.substr(0, 2);
      i_ += 1;
      a = compare(op, a, relation());
    }
    return a;
  }

  Val relation() {
    Val a = shift();
    while (is("<") || is(">") || is("<=") || is(">=")) {
      std::string op = at().text;
      i_ += 1;
      a = compare(op, a, shift());
    }
    return a;
  }

  Val compare(const std::string& op, Val a, Val b) {
    if (a.type == "text" || b.type == "text") throw Stay{"text is compared", "Compare an enum."};
    if (is_number(a.type) && is_number(b.type)) {
      if (a.type != b.type) {
        a = js_number(promote(a));
        b = js_number(promote(b));
      }
      std::string type = joined(a.type, b.type);
      if (type != "flexi" && type != "flexf") {
        a = as(a, type);
        b = as(b, type);
      }
    } else if (a.type != b.type) {
      throw Stay{"`" + op + "` compares " + a.type + " with " + b.type, "Convert it in the source."};
    }
    return {wrap(a, kCompare, false) + " " + op + " " + wrap(b, kCompare, true), "bool", kCompare};
  }

  Val shift() {
    Val a = additive();
    while (is("<<") || is(">>") || is(">>>")) {
      std::string op = at().text;
      i_ += 1;
      a = bits(op, op, a, additive(), 60);
    }
    return a;
  }

  Val additive() {
    Val a = multiply();
    while (is("+") || is("-")) {
      std::string op = at().text;
      i_ += 1;
      Val b = multiply();
      a = f_.ts && op == "+" && (a.type == "text" || b.type == "text") ? joined_text(a, b) : binary(op, a, b, kAdd);
    }
    return a;
  }

  // Two pieces of text, as one text with holes. A value stands in its hole as it is.
  Val joined_text(const Val& a, const Val& b) {
    if (a.type != "text" || b.type != "text") throw Stay{"a number joins text, and JS spells a number its own way", "Print it where it's shown."};
    auto piece = [](const Val& v) { return v.spelled ? v.text.substr(1, v.text.size() - 2) : "{" + v.text + "}"; };
    Val out{"\"" + piece(a) + piece(b) + "\"", "text", 100};
    out.spelled = true;
    return out;
  }

  Val multiply() {
    Val a = unary();
    while (is("*") || is("/") || is("%")) {
      std::string op = at().text;
      if (op == "%") throw Stay{"it uses % , whose sign Molten's wrap doesn't share", "Use wrap(a, n) if a is never negative, or keep it wrapped."};
      i_ += 1;
      a = binary(op, a, unary(), kMul);
    }
    return a;
  }

  Val unary() {
    if (accept("-")) {
      Val v = unary();
      if (!is_number(v.type)) throw Stay{"`-` works on a " + v.type, "Convert it in the source."};
      v = promote(v);
      if (f_.ts && v.known) return real_literal(-v.real);
      if (v.known && is_int(v.type)) {
        if (signed_int(v.type) && wrap_to(-v.whole, v.type) != -v.whole) throw Stay{"a literal's negative doesn't fit its type", "Name the value in the source."};
        return whole_literal(wrap_to(-v.whole, v.type), v.type);
      }
      return {"-" + wrap(v, kUnary, false), v.type, kUnary};
    }
    if (accept("+")) return promote(unary());
    if (accept("!")) {
      Val v = unary();
      if (v.type != "bool") throw Stay{"a " + v.type + " is read as true or false", "Compare it with something."};
      return {"!" + wrap(v, kUnary, false), "bool", kUnary};
    }
    if (is("~") || is("++") || is("--") || is("*") || is("&") || is("new") || is("await") || is("typeof") || is("delete")) throw Stay{"it uses `" + at().text + "`", "Molten has no such step."};
    return postfix();
  }

  Val postfix() {
    Val v = primary();
    for (;;) {
      if (f_.ts && is("!")) {
        i_ += 1;
      } else if (is("[")) {
        i_ += 1;
        Val k = ternary();
        need("]");
        if (v.type.empty() || v.type[0] != '[') throw Stay{"a " + v.type + " is indexed", "Index a list or an array."};
        if (whole_.count(k.text) != 0) k = {whole_.at(k.text), "i32", 100};
        if (!is_int(k.type)) throw Stay{"a list is indexed by a number that may not be whole", "Index by an integer."};
        size_t semi = v.type.find(';');
        std::string elem = semi == std::string::npos ? v.type.substr(1, v.type.size() - 2) : v.type.substr(1, semi - 1);
        v = {wrap(v, 100, false) + "[" + k.text + "]", elem, 100};
        if (f_.ts && is_number(elem) && elem != "f64") v = cast(v, "f64");  // A typed array read is a JS number at once.
      } else if (is(".") || is("->")) {
        std::string op = at().text;
        i_ += 1;
        std::string field = at().text;
        i_ += 1;
        if (field == "size" && is("(") && is(")", 1) && !f_.ts) {
          i_ += 2;
          v = cast({v.text + ".count", "i32", 100}, "u64");
        } else if (field == "data" && is("(") && is(")", 1) && !v.type.empty() && v.type[0] == '[') {
          i_ += 2;
        } else if (field == "length" && f_.ts && v.type != "text") {
          std::string count = v.text + ".count";
          v = cast({count, "i32", 100}, "f64");
          v.count = count;
        } else if (field == "length" && f_.ts && v.type == "text") {
          std::string count = "utf16_size(" + v.text + ")";
          v = cast({count, "i32", 100}, "f64");
          v.count = count;
        } else if (field == "charCodeAt" && f_.ts && v.type == "text" && is("(")) {
          i_ += 1;
          Val k = ternary();
          need(")");
          if (whole_.count(k.text) != 0) k = {whole_.at(k.text), "i32", 100};
          if (!int_type(k.type) && k.type != "flexi") throw Stay{"text is read at a number that may not be whole", "Index by an integer."};
          v = {"f64(utf16_at(" + v.text + ", " + as(k, "i32").text + "))", "f64", 100};
        } else if (is("(")) {
          throw Stay{"it calls a method, `" + field + "`", "Call a fn."};
        } else {
          const TypeDecl* d = r_.find_type(v.type);
          if (d == nullptr) throw Stay{"it reads `" + field + "` of a " + v.type, "Give it a plain type."};
          std::string type;
          for (const Field& q : d->fields) {
            if (q.name == field) type = q.type;
          }
          if (type.empty()) throw Stay{v.type + " has no field `" + field + "`", "Read a field the struct has."};
          v = {v.text + "." + field, type, 100};
        }
      } else if (is("as") && f_.ts) {
        throw Stay{"it casts with `as`", "Say the type where the value is made."};
      } else {
        return v;
      }
    }
  }

  // An explicit cast, which a literal can't take by sitting beside something.
  Val converted(const Val& v, const std::string& to) {
    if (v.type == to) return v;
    if (!v.known || f_.ts || !is_int(v.type)) return cast(v, to);
    if (is_int(to)) return as(v, to);
    return {real_text(to == "f32" ? static_cast<float>(v.whole) : static_cast<double>(v.whole)), to, v.whole < 0 ? kUnary : 100};
  }

  Val call_math(const std::string& name) {
    need("(");
    std::vector<Val> args;
    while (!is(")")) {
      args.push_back(ternary());
      if (!accept(",")) break;
    }
    need(")");
    if (name == "imul") {
      if (args.size() != 2) throw Stay{"Math.imul takes two values", "Pass two."};
      Val x = js_int32(args[0]), y = js_int32(args[1]);
      if (x.known && y.known) return js_word(wrap_to(x.whole * y.whole, "i32"), "i32");
      return {"i32(" + wrap(x, kMul, false) + " * " + wrap(y, kMul, true) + ", wrap)", "i32", 100};
    }
    if (name == "clz32" || name == "fround" || name == "trunc") {
      if (args.size() != 1) throw Stay{"Math." + name + " takes one value", "Pass one."};
      if (name == "clz32") {
        Val x = js_uint32(args[0]);
        return {"clz(" + (x.known ? cast(x, "u32").text : x.text) + ")", "i32", 100};
      }
      Val a = as_double(args[0]);
      if (a.known) a = cast(a, "f64");
      if (name == "fround") return {"f64(f32(" + a.text + ", near))", "f64", 100};
      return {"if " + wrap(a, kCompare, false) + " < 0.0 { ceil(" + a.text + ") } else { floor(" + a.text + ") }", "f64", kIf};
    }
    const std::string one = name == "sqrt" || name == "floor" || name == "ceil" || name == "abs" ? name : "";
    if (!one.empty()) {
      if (args.size() != 1) throw Stay{name + " takes one argument here", "Pass one."};
      if (args[0].type == "f32") throw Stay{name + " of an f32", "Convert to f64 in the source."};
      Val a = args[0].type == "flexi" || is_int(args[0].type) ? cast(args[0], "f64") : args[0];
      return {name + "(" + a.text + ")", "f64", 100};
    }
    if (args.size() < 2) throw Stay{name + " of fewer than two values", "Pass two."};
    Val out = as_double(args[0]);
    for (size_t k = 1; k < args.size(); k += 1) out = {name + "(" + out.text + ", " + as_double(args[k]).text + ")", "f64", 100};
    return out;
  }

  Val as_double(const Val& v) { return v.type == "flexi" || v.type == "flexf" ? Val{v.text, "f64", v.prec} : as(v, "f64"); }

  Val call_fn(const std::string& name) {
    const Fn* callee = all_.at(name);
    need("(");
    std::vector<Val> args;
    while (!is(")")) {
      args.push_back(ternary());
      if (!accept(",")) break;
    }
    need(")");
    if (callee->params.size() < args.size()) throw Stay{"it passes " + name + " too many arguments", "Pass what it takes."};
    if (callee->params.size() > args.size()) throw Stay{"it leaves a default of `" + name + "` to fill in", "Pass every argument: a Molten call has no defaults here."};
    std::string text = name + "(";
    for (size_t k = 0; k < args.size(); k += 1) text += (k > 0 ? ", " : "") + as(args[k], callee->params[k].type).text;
    f_.calls.insert(name);
    return {text + ")", callee->returns, 100};
  }

  Val primary() {
    const Token t = at();
    if (t.kind == Token::Number) {
      i_ += 1;
      if (f_.ts) {
        double x = 0;
        if (!read_ts_number(t.text, x)) throw Stay{"it holds a number JS doesn't keep as a double: `" + t.text + "`", "Use a plain number."};
        return real_literal(x);
      }
      CppNumber n = read_cpp_number(t.text);
      if (!n.why.empty()) throw Stay{n.why, "Write a plain literal."};
      if (n.type == "flexf") {
        if (n.single) throw Stay{"it holds an f32 literal", "Keep f32 maths wrapped for now."};
        return {n.text, "flexf", 100};
      }
      return whole_literal(n.whole, n.type, n.text);
    }
    if (accept("(")) {
      Val v = ternary();
      need(")");
      return v;
    }
    if (t.kind == Token::Text) {
      static const std::regex plain("^[\"'`][A-Za-z0-9 |:_.,/-]*[\"'`]$");
      if (!f_.ts || !std::regex_match(t.text, plain)) throw Stay{"it holds text", "Keep text out of a fn's maths."};
      i_ += 1;
      Val out{"\"" + t.text.substr(1, t.text.size() - 2) + "\"", "text", 100};
      out.spelled = true;
      return out;
    }
    if (t.kind != Token::Word) throw Stay{"part of it doesn't read as Molten: `" + t.text + "`", "Split the line into plain steps."};
    if (t.text == "true" || t.text == "false") {
      i_ += 1;
      return {t.text, "bool", 100};
    }
    if (t.text == "Infinity") {
      i_ += 1;
      return {"inf", "f64", 100};
    }
    if (t.text == "NaN" && f_.ts) {
      i_ += 1;
      return {"nan", "f64", 100};
    }
    if (t.text == "function") throw Stay{"it makes a closure", "Molten has no closures: make it a fn."};
    if (t.text == "Math") {
      i_ += 1;
      need(".");
      std::string name = at().text;
      i_ += 1;
      if (name == "sqrt" || name == "floor" || name == "ceil" || name == "abs" || name == "min" || name == "max" || name == "imul" || name == "clz32" || name == "fround" || name == "trunc") return call_math(name);
      throw Stay{"it calls Math." + name, "Molten has no " + name + " yet: keep this wrapped until it has one, with the same bits."};
    }
    if (t.text == "static_cast") {
      i_ += 2;
      size_t from = i_;
      int angle = 1;
      while (angle > 0 && i_ < f_.body_to) {
        if (is("<")) angle += 1;
        if (is(">")) angle -= 1;
        if (is(">>")) angle -= 2;
        i_ += 1;
      }
      Tokens spelled(t_.begin() + static_cast<long>(from), t_.begin() + static_cast<long>(i_) - 1);
      std::string to = r_.type_of(spelled, 0, spelled.size(), false);
      need("(");
      Val v = ternary();
      need(")");
      if (!is_number(to) || !is_number(v.type)) throw Stay{"a cast to `" + to + "`", "Cast between numbers."};
      return converted(v, to);
    }
    // A name, maybe qualified.
    std::string name = t.text;
    i_ += 1;
    std::string plain = name;
    while (is("::")) {
      i_ += 1;
      if (at().kind != Token::Word) throw Stay{"part of it doesn't read as Molten", "Split the line into plain steps."};
      name += "::" + at().text;
      plain = at().text;
      i_ += 1;
    }
    if (is("<") && (plain == "numeric_limits")) {
      while (!is("(") && i_ < f_.body_to) i_ += 1;
      need("(");
      need(")");
      return {"inf", "f64", 100};
    }
    if (is("(")) {
      static const std::map<std::string, std::string> maths = {{"std::sqrt", "sqrt"}, {"std::fabs", "abs"}, {"std::floor", "floor"}, {"std::ceil", "ceil"}, {"js::min", "min"}, {"js::max", "max"}};
      auto m = maths.find(name);
      if (m != maths.end()) return call_math(m->second);
      if (name == "double" || name == "float" || name == "int") {
        need("(");
        Val v = ternary();
        need(")");
        return converted(v, name == "double" ? "f64" : name == "float" ? "f32" : "i32");
      }
      if (name == "std::isnan") {
        need("(");
        Val v = ternary();
        need(")");
        if (!is_float(v.type)) throw Stay{"it asks if a whole number is NaN", "Compare a real."};
        return {wrap(v, kCompare, false) + " != " + wrap(v, kCompare, true), "bool", kCompare};
      }
      if (name.find("::") == std::string::npos && all_.count(name) != 0) return call_fn(name);
      throw Stay{"it calls `" + name + "`, which isn't in this melt", "Add its file to the melt, or give Molten the same function with the same bits."};
    }
    auto local = names_.find(name);
    if (local != names_.end()) {
      if (branch_writes_.count(name) != 0) throw Stay{"a value is read after it changed in a branch", "Give the new value its own name."};
      return {local->second.text, local->second.type, 100};
    }
    for (const Const& c : r_.consts) {
      if (c.name != name) continue;
      if (!c.bad.empty()) throw Stay{"it reads `" + name + "`, and " + c.bad, "Give that const a plain value."};
      f_.reads.insert(name);
      return {c.name, c.type, 100};
    }
    throw Stay{"it reads `" + name + "`, which isn't in this melt", "Add its file to the melt, or pass it in."};
  }

  // --- Statements. ---

  std::string fresh(const std::string& name) {
    for (int n = 2;; n += 1) {
      std::string text = name + "_" + std::to_string(n);
      if (seen_.insert(text).second) return text;
    }
  }

  void emit_let(const std::string& name, Val v) {
    if (v.type == "flexi" || v.type == "flexf") v = cast(v, f_.ts || v.type == "flexf" ? "f64" : "i32");
    // A bare number takes its type from where it's read, and a let has no such place, so it says it.
    if (v.type != "i32" && (v.known || (!v.text.empty() && v.text.find_first_not_of("0123456789.") == std::string::npos))) v = cast(v, v.type);
    if (!seen_.insert(name).second) {
      std::string text = fresh(name);
      lines_.push_back(indent() + "let " + text + " = " + v.text);
      names_[name] = {text, v.type};
      return;
    }
    lines_.push_back(indent() + "let " + name + " = " + v.text);
    names_[name] = {name, v.type};
  }

  bool at_type() const {
    if (f_.ts) return false;
    static const std::set<std::string> words = {"const", "double", "float", "int", "bool", "auto", "unsigned", "signed", "short", "long", "std", "constexpr", "char", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t", "size_t"};
    if (at().kind != Token::Word) return false;
    if (words.count(at().text) != 0) return true;
    return r_.known_type(at().text) && at(1).kind == Token::Word;
  }

  void cpp_local() {
    size_t from = i_;
    while (at().text != "=" && at().text != ";" && at().text != "(" && at().text != "{" && at().text != "[" && i_ < f_.body_to) i_ += 1;
    if (is("(") || is("{") || is("[")) throw Stay{"it makes a local by a form this pass doesn't read", "Write `type name = value`."};
    if (is(";")) throw Stay{"a local starts with no value", "Give it its value where it's made."};
    size_t name_at = i_ - 1;
    Tokens type(t_.begin() + static_cast<long>(from), t_.begin() + static_cast<long>(name_at));
    bool pointer = !type.empty() && type.back().text == "*";
    if (pointer) type.pop_back();
    bool any = type.size() == 1 && type[0].text == "auto";
    if (type.size() == 2 && type[0].text == "const" && type[1].text == "auto") any = true;
    std::string want = any ? "" : r_.type_of(type, 0, type.size(), false);
    if (!any && want.empty()) throw Stay{"a local has a type Molten has no shape for", "Give it a plain type."};
    for (;;) {
      std::string name = t_[name_at].text;
      need("=");
      if (at().kind == Token::Mark && (is("[") || is("{"))) throw Stay{"it makes a closure or a list in place", "Molten has no closures or list literals: make it a fn."};
      Val v = ternary();
      if (pointer) {  // `const float* d = g.data.data()` is another name for the list.
        if (v.type.empty() || v.type[0] != '[') throw Stay{"it holds a pointer", "Index the list itself."};
        names_[name] = {v.text, v.type};
        if (!accept(",")) break;
        name_at = i_;
        i_ += 1;
        continue;
      }
      if (!want.empty()) v = as(v, want);
      emit_let(name, v);
      if (!accept(",")) break;
      name_at = i_;
      i_ += 1;
    }
    need(";");
  }

  void ts_local() {
    i_ += 1;  // const, let or var.
    for (;;) {
      if (is("[") || is("{")) throw Stay{"it unpacks a value", "Name each value."};
      std::string name = at().text;
      i_ += 1;
      if (is(":")) throw Stay{"a local says its own type", "Let the value say it."};
      if (is("<")) throw Stay{"part of it doesn't read as Molten", "Split the line into plain steps."};
      if (!accept("=")) throw Stay{"a local starts with no value", "Give it its value where it's made."};
      if (is("[") || is("{")) throw Stay{"it builds a list or an object in place", "Molten has no literals for these: make a type and a fn."};
      if (is("(") ) {
        size_t mark = i_;
        int depth = 0;
        do {
          if (is("(")) depth += 1;
          if (is(")")) depth -= 1;
          i_ += 1;
        } while (depth > 0 && i_ < f_.body_to);
        bool arrow = is("=>") || is(":");
        i_ = mark;
        if (arrow) throw Stay{"it makes a closure", "Molten has no closures: make it a fn."};
      }
      emit_let(name, ternary());
      if (!accept(",")) break;
    }
    need(";");
  }

  void assignment() {
    std::string name = at().text;
    if (at().kind != Token::Word || names_.count(name) == 0) throw Stay{"it writes to something other than a local", "A fn is pure: return the new value."};
    i_ += 1;
    if (is("[") || is(".") || is("->")) throw Stay{"it writes into a list or a struct", "A fn is pure: return the new value."};
    std::string op = at().text;
    if (op == "++" || op == "--") throw Stay{"it counts a local up or down", LOOP_FIX};
    bool js_word_op = f_.ts && (op == "|=" || op == "&=" || op == "<<=" || op == ">>=" || op == ">>>=");
    if (op != "=" && op != "+=" && op != "-=" && op != "*=" && op != "/=" && op != "^=" && !js_word_op) throw Stay{"a call or step stands alone, so it's for its effect", "A fn is pure: use what it returns."};
    i_ += 1;
    Val v = ternary();
    if (!fake_semicolon_) need(";");
    Name old = names_.at(name);
    if (op != "=") {
      const std::string sym = op.substr(0, 1);
      if (js_word_op) v = js_bits(op.substr(0, op.size() - 1), op.substr(0, op.size() - 1), {old.text, old.type, 100}, v, op[0] == '|' ? 40 : 50);
      else if (sym == "^") v = bits("^", "xor", {old.text, old.type, 100}, v, kBits);
      else v = binary(sym, {old.text, old.type, 100}, v, sym == "+" || sym == "-" ? kAdd : kMul);
    }
    v = as(v, old.type);
    if (in_branch_ > 0) {
      if (branch_writes_.count(name) != 0) throw Stay{"a value changes twice in a branch", "Give the new value its own name."};
      branch_writes_[name] = v.text;
      return;
    }
    std::string text = fresh(name);
    lines_.push_back(indent() + "let " + text + " = " + v.text);
    names_[name] = {text, old.type};
  }

  std::vector<std::string> branch(std::map<std::string, std::string>& writes, bool& returned) {
    auto outer_lines = std::move(lines_);
    auto outer_writes = std::move(branch_writes_);
    auto outer_names = names_;
    lines_.clear();
    branch_writes_.clear();
    in_branch_ += 1;
    depth_ += 1;
    if (accept("{")) {
      while (!is("}") && i_ < f_.body_to) statement();
      need("}");
    } else {
      statement();
    }
    depth_ -= 1;
    in_branch_ -= 1;
    std::vector<std::string> out = std::move(lines_);
    writes = std::move(branch_writes_);
    lines_ = std::move(outer_lines);
    branch_writes_ = std::move(outer_writes);
    names_ = outer_names;
    returned = !out.empty() && out.back().find("return ") != std::string::npos;
    return out;
  }

  void if_statement() {
    i_ += 1;
    need("(");
    Val c = ternary();
    need(")");
    if (c.type != "bool") throw Stay{"a " + c.type + " is read as true or false", "Compare it with something."};
    std::map<std::string, std::string> then_writes, else_writes;
    bool then_back = false, else_back = false;
    std::vector<std::string> then_lines = branch(then_writes, then_back), else_lines;
    bool has_else = accept("else");
    if (has_else) else_lines = branch(else_writes, else_back);
    if (then_writes.empty() && else_writes.empty()) {
      if (!then_back && !(has_else && then_back && else_back)) throw Stay{"a branch does neither a return nor a write", "Return from it."};
      lines_.push_back(indent() + "if " + c.text + " {");
      lines_.insert(lines_.end(), then_lines.begin(), then_lines.end());
      if (has_else) {
        if (!else_back) throw Stay{"one branch returns and one goes on", "Return from both, or use a plain if and carry on."};
        lines_.push_back(indent() + "} else {");
        lines_.insert(lines_.end(), else_lines.begin(), else_lines.end());
      }
      lines_.push_back(indent() + "}");
      return;
    }
    if (!then_lines.empty() || !else_lines.empty()) throw Stay{"a branch both writes and does other steps", "Write each new value as a single if value."};
    if (in_branch_ > 0) throw Stay{"a nested branch writes", "Write each new value as a single if value."};
    std::set<std::string> names;
    for (const auto& [k, v] : then_writes) names.insert(k);
    for (const auto& [k, v] : else_writes) names.insert(k);
    for (const std::string& name : names) {
      Name old = names_.at(name);
      std::string a = then_writes.count(name) != 0 ? then_writes[name] : old.text;
      std::string b = else_writes.count(name) != 0 ? else_writes[name] : old.text;
      std::string text = fresh(name);
      lines_.push_back(indent() + "let " + text + " = if " + c.text + " { " + a + " } else { " + b + " }");
      names_[name] = {text, old.type};
    }
  }

  // Where the bracket that closes the one at `open` is, in `open` to f_.body_to.
  size_t closing(size_t open, const std::string& left, const std::string& right) const {
    int depth = 0;
    for (size_t k = open; k < f_.body_to; k += 1) {
      if (t_[k].kind == Token::Text) continue;
      if (t_[k].text == left) depth += 1;
      if (t_[k].text == right && --depth == 0) return k;
    }
    throw Stay{"part of it doesn't read as Molten: a bracket doesn't close", "Split the line into plain steps."};
  }

  static bool writes_at(const Tokens& t, size_t k) {
    static const std::set<std::string> ops = {"=", "+=", "-=", "*=", "/=", "^=", "|=", "&=", "<<=", ">>=", "%=", "++", "--"};
    return k + 1 < t.size() && t[k + 1].kind != Token::Text && ops.count(t[k + 1].text) != 0;
  }

  // `for (int i = a; i < b; ++i) { ... }` becomes a fold, with one fn for one turn. Whatever a turn changes is carried, in a
  // type when that's more than one value. `j = i` beside the count, as a polygon walks its edges, is carried the same way.
  void for_statement() {
    if (in_branch_ > 0) throw Stay{"a loop sits in a branch", LOOP_FIX};
    if (in_turn_) throw Stay{"a loop sits inside a loop", LOOP_FIX};
    f_.loops = true;
    i_ += 1;
    size_t open = i_;
    need("(");
    size_t close = closing(open, "(", ")");
    static const std::set<std::string> count_words = {"let", "var", "int", "unsigned", "long", "std", "::", "size_t", "uint32_t", "int32_t", "uint64_t", "int64_t"};
    while (count_words.count(at().text) != 0 && !is("=", 1)) i_ += 1;
    if (i_ == open + 1 || !is("=", 1)) throw Stay{"its loop doesn't start by naming a count", LOOP_FIX};
    std::string declared;
    if (!f_.ts) {
      Tokens spelled(t_.begin() + static_cast<long>(open) + 1, t_.begin() + static_cast<long>(i_));
      declared = r_.type_of(spelled, 0, spelled.size(), false);
    }
    std::string count = at().text;
    i_ += 1;
    need("=");
    Val low = ternary();
    if (!is_int(low.type) && low.text != "0") throw Stay{"its count doesn't start whole", LOOP_FIX};
    std::vector<std::pair<std::string, Val>> extra;
    while (accept(",")) {
      std::string name = at().text;
      i_ += 1;
      need("=");
      extra.emplace_back(name, ternary());
    }
    need(";");
    if (!is(count) || !is("<", 1)) throw Stay{"its loop doesn't stop at `" + count + " < a limit`", LOOP_FIX};
    i_ += 2;
    size_t limit_from = i_;
    Val limit = ternary();
    size_t limit_to = i_;
    need(";");
    size_t step_from = i_;
    while (i_ < close) i_ += 1;
    size_t step_to = i_;
    bool counted = false;
    std::vector<std::pair<size_t, size_t>> extra_steps;
    for (size_t k = step_from; k < step_to;) {
      size_t end = k;
      int depth = 0;
      while (end < step_to && !(depth == 0 && t_[end].text == ",")) {
        if (t_[end].text == "(") depth += 1;
        if (t_[end].text == ")") depth -= 1;
        end += 1;
      }
      bool plain = (end - k == 2 && ((t_[k].text == "++" && t_[k + 1].text == count) || (t_[k].text == count && t_[k + 1].text == "++")));
      bool by_one = end - k == 3 && t_[k].text == count && t_[k + 1].text == "+=" && t_[k + 2].text == "1";
      if (plain || by_one) {
        counted = true;
      } else {
        bool known = false;
        for (const auto& e : extra) known = known || e.first == t_[k].text;
        if (!known) throw Stay{"its loop doesn't count up by one", LOOP_FIX};
        extra_steps.emplace_back(k, end);
      }
      k = end + 1;
    }
    if (!counted) throw Stay{"its loop doesn't count up by one", LOOP_FIX};
    need(")");
    size_t body_from = i_, body_to;
    if (is("{")) {
      body_to = closing(i_, "{", "}");
      body_from += 1;
    } else {
      int depth = 0;
      for (body_to = i_; body_to < f_.body_to; body_to += 1) {
        const std::string& s = t_[body_to].text;
        if (s == "(" || s == "{") depth += 1;
        if (s == ")" || s == "}") depth -= 1;
        if (s == ";" && depth == 0) {
          body_to += 1;
          break;
        }
      }
    }
    size_t after = t_[body_to].text == "}" && is("{") ? body_to + 1 : body_to;

    // What a turn writes and what it reads.
    std::vector<std::string> carried;
    std::set<std::string> read;
    auto scan = [&](size_t from, size_t to) {
      for (size_t k = from; k < to; k += 1) {
        const Token& w = t_[k];
        if (w.kind == Token::Text) continue;
        if (w.text == "return" || w.text == "break" || w.text == "continue") throw Stay{"it leaves its loop early, with `" + w.text + "`", LOOP_FIX};
        if (w.text == "for" || w.text == "while" || w.text == "do") throw Stay{"a loop sits inside a loop", LOOP_FIX};
        if (w.kind != Token::Word || names_.count(w.text) == 0 || (k > 0 && (t_[k - 1].text == "." || t_[k - 1].text == "->"))) continue;
        if (k > 0 && (t_[k - 1].kind == Token::Word || t_[k - 1].text == ">" || t_[k - 1].text == "&") && writes_at(t_, k) && t_[k - 1].text != "return") throw Stay{"a local in a turn hides `" + w.text + "`", LOOP_FIX};
        read.insert(w.text);
        bool bumped = k > 0 && (t_[k - 1].text == "++" || t_[k - 1].text == "--");
        if ((writes_at(t_, k) || bumped) && std::find(carried.begin(), carried.end(), w.text) == carried.end()) carried.push_back(w.text);
      }
    };
    scan(body_from, body_to);
    if (names_.count(count) != 0) throw Stay{"its count hides a name", LOOP_FIX};
    for (const auto& e : extra) {
      if (names_.count(e.first) != 0) throw Stay{"its second count hides a name", LOOP_FIX};
      carried.push_back(e.first);
    }
    if (carried.empty()) throw Stay{"it loops and changes nothing", LOOP_FIX};
    for (size_t k = limit_from; k < limit_to; k += 1) {
      if (t_[k].kind == Token::Word && std::find(carried.begin(), carried.end(), t_[k].text) != carried.end()) throw Stay{"a loop's limit changes as it runs", LOOP_FIX};
    }

    // One turn, as its own fn.
    // A C++ count has the type it says. A JS count is a number, and any limit past an i32 still counts right in an i64.
    std::string count_type = is_int(declared) ? declared : !limit.count.empty() || limit.type == "flexi" ? "i32" : is_int(limit.type) ? limit.type : f_.ts ? "i64" : "i32";
    turns_ += 1;
    std::string suffix = turns_ == 1 ? "" : std::to_string(turns_);
    std::string base = f_.name;
    std::replace(base.begin(), base.end(), '.', '_');
    std::string state_type = base + "_carried" + suffix, turn_fn = base + "_turn" + suffix;
    bool single = carried.size() == 1;
    auto outer_names = names_;
    auto outer_lines = std::move(lines_);
    auto outer_seen = seen_;
    auto outer_whole = whole_;
    auto type_of_carried = [&](const std::string& name) {
      for (const auto& e : extra) {
        if (e.first != name) continue;
        const Val& v = e.second;
        return v.type == "flexi" || v.type == "flexf" ? std::string(f_.ts || v.type == "flexf" ? "f64" : "i32") : v.type;
      }
      return outer_names.at(name).type;
    };
    std::string head = "fn " + turn_fn + "(carried: " + (single ? type_of_carried(carried[0]) : state_type) + ", " + count + ": " + count_type;
    std::string args = "carried, " + count;
    std::map<std::string, Name> inner;
    seen_ = {"carried", count};
    for (const std::string& name : read) {
      if (std::find(carried.begin(), carried.end(), name) != carried.end()) continue;
      head += ", " + name + ": " + outer_names.at(name).type;
      args += ", " + outer_names.at(name).text;
      inner[name] = {name, outer_names.at(name).type};
      seen_.insert(name);
    }
    for (const auto& s : extra_steps) {
      size_t mark = i_;
      i_ = s.first;
      scan(s.first, s.second);
      i_ = mark;
    }
    for (const std::string& name : read) {
      if (inner.count(name) != 0 || std::find(carried.begin(), carried.end(), name) != carried.end()) continue;
      head += ", " + name + ": " + outer_names.at(name).type;
      args += ", " + outer_names.at(name).text;
      inner[name] = {name, outer_names.at(name).type};
      seen_.insert(name);
    }
    for (const std::string& name : carried) inner[name] = {single ? "carried" : "carried." + name, type_of_carried(name)};
    if (f_.ts) {
      inner[count] = {"f64(" + count + ")", "f64"};  // JS numbers: `o * 31` stays a double, and indexes by the whole count.
      whole_["f64(" + count + ")"] = count_type == "i32" ? count : "i32(" + count + ")";
    } else {
      inner[count] = {count, count_type};
    }
    for (const auto& e : extra) {
      if (is_float(type_of_carried(e.first))) whole_[inner[e.first].text] = "i32(" + inner[e.first].text + ")";
    }
    names_ = std::move(inner);
    lines_.clear();
    in_turn_ = true;
    int outer_depth = depth_;
    depth_ = 1;
    size_t outer_to = f_.body_to;
    f_.body_to = body_to;
    i_ = body_from;
    while (i_ < body_to) statement();
    for (const auto& s : extra_steps) {
      f_.body_to = s.second;
      i_ = s.first;
      fake_semicolon_ = true;
      assignment();
      fake_semicolon_ = false;
    }
    f_.body_to = outer_to;
    in_turn_ = false;
    depth_ = outer_depth;
    std::string back;
    if (single) {
      back = names_.at(carried[0]).text;
    } else {
      back = state_type + "(";
      for (size_t k = 0; k < carried.size(); k += 1) back += (k > 0 ? ", " : "") + names_.at(carried[k]).text;
      back += ")";
    }
    std::string text = "\n" + head + ") -> " + (single ? type_of_carried(carried[0]) : state_type) + " {\n";
    for (const std::string& l : lines_) text += l + "\n";
    text += "  return " + back + "\n}\n";
    if (!single) {
      std::string type = "\ntype " + state_type + " {\n";
      for (const std::string& name : carried) type += "  " + name + ": " + type_of_carried(name) + "\n";
      f_.helpers += type + "}\n";
    }
    f_.helpers += text;
    names_ = std::move(outer_names);
    lines_ = std::move(outer_lines);
    seen_ = std::move(outer_seen);
    whole_ = std::move(outer_whole);

    // The fold, and each value as it stands after the last turn.
    std::string start;
    for (size_t k = 0; k < carried.size(); k += 1) {
      const std::string& name = carried[k];
      std::string value;
      for (const auto& e : extra) {
        if (e.first == name) value = as(e.second, type_of_carried(name)).text;
      }
      if (value.empty()) value = names_.at(name).text;
      start += (k > 0 ? ", " : "") + value;
    }
    if (!single) start = state_type + "(" + start + ")";
    std::string high = !limit.count.empty() ? limit.count : is_int(limit.type) ? as(limit, count_type).text : count_type + "(ceil(" + limit.text + "))";
    std::string from = is_int(low.type) ? as(low, count_type).text : low.text;
    std::string result = fresh("turns");
    lines_.push_back(indent() + "let " + result + " = fold(" + count + " in " + from + ".." + high + ", carried = " + start + ", " + turn_fn + "(" + args + "))");
    for (const std::string& name : carried) {
      bool outer = names_.count(name) != 0;
      if (!outer) continue;
      if (single) {
        names_[name] = {result, names_.at(name).type};
      } else {
        std::string after_name = fresh(name);
        lines_.push_back(indent() + "let " + after_name + " = " + result + "." + name);
        names_[name] = {after_name, names_.at(name).type};
      }
    }
    i_ = after;
  }

  void statement() {
    if (accept(";")) return;
    if (is("{")) {
      accept("{");
      while (!is("}") && i_ < f_.body_to) statement();
      need("}");
      return;
    }
    if (is("return")) {
      i_ += 1;
      if (is("{") || is("[")) throw Stay{"it returns a list or a struct built in place", "Molten has no literals for these: build it with a constructor fn."};
      if (is(";")) throw Stay{"it returns nothing here", "Return a value."};
      Val v = ternary();
      need(";");
      lines_.push_back(indent() + "return " + as(v, f_.returns).text);
      return;
    }
    if (is("if")) {
      if_statement();
      return;
    }
    if (is("for")) {
      for_statement();
      return;
    }
    if (!f_.ts && is("(") && is("void", 1) && is(")", 2) && at(3).kind == Token::Word && is(";", 4)) {
      i_ += 5;  // `(void)x;` says a value goes unused, and does nothing.
      return;
    }
    if (is("while") || is("do")) throw Stay{"it loops, changing state from turn to turn", LOOP_FIX};
    if (is("switch") || is("try") || is("throw") || is("yield") || is("break") || is("continue")) throw Stay{"it uses `" + at().text + "`", "Molten has no such step: use an if."};
    if (f_.ts && (is("const") || is("let") || is("var"))) {
      ts_local();
      return;
    }
    if (at_type()) {
      cpp_local();
      return;
    }
    assignment();
  }

  Fn& f_;
  const Reader& r_;
  const std::map<std::string, const Fn*>& all_;
  const Tokens& t_;
  size_t i_ = 0;
  int depth_ = 1;
  int in_branch_ = 0;
  std::map<std::string, Name> names_;
  std::set<std::string> seen_;
  std::map<std::string, std::string> branch_writes_;
  std::vector<std::string> lines_;
  std::map<std::string, std::string> whole_;  // A value known to be whole, and how to index by it.
  int turns_ = 0;
  bool in_turn_ = false;
  bool fake_semicolon_ = false;  // A step in a for's head has no `;` of its own.
};

// --- Output. ---

std::string signature(const Fn& f) {
  std::string out = f.name + "(";
  for (size_t k = 0; k < f.params.size(); k += 1) out += (k > 0 ? ", " : "") + std::string(f.params[k].writes ? "mut " : "") + f.params[k].name + ": " + f.params[k].type;
  return out + ") -> " + f.returns;
}

std::string render(const std::string& module, const std::vector<std::string>& files, Reader& r, std::vector<Fn*>& order, std::string& stubs) {
  std::string head = "// Melted by molten from";
  for (const std::string& f : files) head += " " + f;
  head += ". Change the source, not this file.\n\n";
  bool wrapped = false;
  for (const Fn* f : order) wrapped = wrapped || f->status == "wrapped" || f->status == "outside";
  std::string out = head + "module " + module + "\n" + (wrapped ? "\nuse stubs\n" : "");
  stubs = head + "module stubs\n\nuse " + module + "\n";
  std::set<std::string> done;
  for (const TypeDecl& d : r.types) {
    if (!d.bad.empty() || !done.insert(d.name).second) continue;
    if (!d.values.empty()) {
      out += "\ntype " + d.name + " = ";
      for (size_t k = 0; k < d.values.size(); k += 1) out += (k > 0 ? " | " : "") + d.values[k];
      out += "\n";
    } else {
      out += "\ntype " + d.name + " {\n";
      for (const Field& f : d.fields) out += "  " + f.name + ": " + f.type + "\n";
      out += "}\n";
    }
  }
  std::set<std::string> const_done;
  int line = 1, stub_line = 1;
  for (char c : out) line += c == '\n';
  for (Const& c : r.consts) {
    if (!c.bad.empty() || !const_done.insert(c.name).second) continue;
    c.first_line = line;
    out += "\nconst " + c.name + ": " + c.type + " = " + c.value + "\n";
    line += 2;
    c.last_line = line;
  }
  for (char c : stubs) stub_line += c == '\n';
  for (Fn* f : order) {
    std::string text;
    if (f->status == "wrapped" || f->status == "outside") {
      text = "\n// From " + f->file + ":" + std::to_string(f->line) + ": " + f->reason + ".\nstub fn " + signature(*f) + "\n";
      f->first_line = stub_line;
      for (char c : text) stub_line += c == '\n';
      f->last_line = stub_line;
      stubs += text;
      continue;
    }
    if (f->status == "matched" || f->status == "converted") {
      text = f->helpers + "\nfn " + signature(*f) + " {\n";
      for (const std::string& l : f->lines) text += l + "\n";
      text += "}\n";
    } else {
      text = "\n// Refused, from " + f->file + ":" + std::to_string(f->line) + ": " + f->name + ": " + f->reason + ".\n";
    }
    f->first_line = line;
    for (char c : text) line += c == '\n';
    f->last_line = line;
    out += text;
  }
  return out;
}

std::string report_json(const std::string& module, const std::vector<std::string>& files, const std::vector<Fn*>& order, const Reader& r, std::map<std::string, int>& counts, bool verified) {
  std::string out = "{\n  \"module\": " + json_string(module) + ",\n  \"verified\": " + (verified ? "true" : "false") + ",\n  \"files\": [";
  for (size_t k = 0; k < files.size(); k += 1) out += (k > 0 ? ", " : "") + json_string(files[k]);
  out += "],\n  \"counts\": {";
  bool first = true;
  for (const char* key : {"matched", "converted", "wrapped", "refused"}) {
    if (counts[key] == 0 && std::string(key) == "converted") continue;
    out += std::string(first ? "" : ", ") + json_string(key) + ": " + std::to_string(counts[key]);
    first = false;
  }
  out += "},\n  \"types\": [";
  first = true;
  std::set<std::string> done;
  for (const TypeDecl& d : r.types) {
    if (!done.insert(d.name).second) continue;
    out += std::string(first ? "\n" : ",\n") + "    {\"name\": " + json_string(d.name) + ", \"file\": " + json_string(d.file) + ", \"line\": " + std::to_string(d.line);
    first = false;
    if (!d.bad.empty()) out += ", \"bad\": " + json_string(d.bad);
    out += ", \"names\": [";
    for (size_t k = 0; k < d.values.size(); k += 1) out += (k > 0 ? ", " : "") + json_string(d.values[k]);
    out += "], \"fields\": [";
    for (size_t k = 0; k < d.fields.size(); k += 1) out += (k > 0 ? ", " : "") + json_string(d.fields[k].name);
    out += "]}";
  }
  out += "\n  ],\n  \"functions\": [";
  first = true;
  for (const Fn* f : order) {
    out += std::string(first ? "\n" : ",\n") + "    {\"name\": " + json_string(f->name) + ", \"file\": " + json_string(f->file) + ", \"line\": " + std::to_string(f->line) + ", \"status\": " + json_string(f->status);
    first = false;
    out += std::string(", \"local\": ") + (f->local ? "true" : "false");
    if (!f->reason.empty()) out += ", \"reason\": " + json_string(f->reason) + ", \"fix\": " + json_string(f->fix);
    if (f->checked > 0) out += ", \"checked\": " + std::to_string(f->checked);
    if (!f->not_run.empty()) out += ", \"not_run\": " + json_string(f->not_run);
    out += ", \"returns\": " + json_string(f->returns) + ", \"returns_source\": " + json_string(f->returns_source) + ", \"params\": [";
    for (size_t k = 0; k < f->params.size(); k += 1) out += std::string(k > 0 ? ", " : "") + "{\"name\": " + json_string(f->params[k].name) + ", \"type\": " + json_string(f->params[k].type) + ", \"source\": " + json_string(f->params[k].source) + "}";
    out += "], \"calls\": [";
    size_t n = 0;
    for (const std::string& c : f->calls) out += (n++ > 0 ? ", " : "") + json_string(c);
    out += "]}";
  }
  return out + "\n  ]\n}\n";
}

}  // namespace

MeltResult melt(const MeltArgs& args) {
  MeltResult result;
  Reader reader;
  std::vector<std::string> names;
  for (const std::string& path : args.inputs) {
    std::string lang = args.lang;
    std::string ext = fs::path(path).extension().string();
    if (lang.empty()) lang = ext == ".ts" ? "ts" : ext == ".cpp" || ext == ".hpp" || ext == ".h" || ext == ".cc" ? "cpp" : "";
    if (lang != "cpp" && lang != "ts") {
      result.error = "`" + (lang.empty() ? path : lang) + "`: melt reads C++ and TypeScript";
      return result;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      result.error = "can't read " + path;
      result.error_code = Code::MOL0603;
      return result;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    std::string name = base_name(path);
    names.push_back(name);
    reader.read(name, buffer.str(), lang == "ts");
  }
  reader.settle();
  // A definition and its declaration can land overloads on one name. A count of arguments can't be called by mistake, so
  // the first keeps the name. The same count could be.
  for (Fn& a : reader.fns) {
    for (Fn& b : reader.fns) {
      if (&a >= &b || a.name != b.name || !a.has_body || !b.has_body || !a.status.empty() || !b.status.empty()) continue;
      for (Fn* f : {&a, &b}) {
        if (f == &a && a.params.size() != b.params.size()) continue;
        f->status = "refused";
        f->reason = "two functions share this name";
        f->fix = "Give one its own name: a Molten name is one fn.";
      }
    }
  }
  for (Const& a : reader.consts) {  // A Molten module has one of each name.
    for (const Const& b : reader.consts) {
      if (a.name == b.name && (a.type != b.type || a.value != b.value)) a.bad = "two consts share this name with different values";
    }
  }

  std::map<std::string, const Fn*> by_name;
  for (Fn& f : reader.fns) {
    if (f.status.empty()) by_name[f.name] = &f;  // A declaration can be called too: it's a stub, and not this melt's to count.
  }
  std::vector<Fn*> order;
  for (Fn& f : reader.fns) {
    if (!f.has_body && !f.ts) {
      if (!f.status.empty()) continue;  // Nothing to say about what's defined outside this melt.
      f.status = "outside";
      f.reason = "it's defined outside this melt";
    }
    order.push_back(&f);
  }
  std::stable_sort(order.begin(), order.end(), [&](const Fn* a, const Fn* b) {
    if (a->file != b->file) return std::find(names.begin(), names.end(), a->file) < std::find(names.begin(), names.end(), b->file);
    return a->line < b->line;
  });
  std::set<std::string> proved;
  if (!args.proved.empty()) {
    std::ifstream in(args.proved);
    if (!in) {
      result.error = "can't read " + args.proved;
      result.error_code = Code::MOL0603;
      return result;
    }
    std::string line;
    while (std::getline(in, line)) {
      if (!line.empty() && line[0] != '#') proved.insert(line);
    }
  }
  for (Fn* f : order) {
    if (!f->status.empty()) continue;
    try {
      if (!f->has_body) continue;
      Body(*f, reader, by_name, reader.files[f->file_index]).run();
      f->status = "converted";
      if (!args.proved.empty()) {
        if (proved.count(f->name) != 0) {
          f->status = "matched";
        } else {
          f->status = "wrapped";
          f->reason = "it converts, but no vector this gate runs sees it";
          f->fix = "Add a vector that reaches it, or wire in the suite that does.";
        }
      }
    } catch (const Stay& s) {
      f->status = "wrapped";
      f->reason = s.reason;
      f->fix = s.fix;
    }
  }

  // A helper private to its file can't be called from outside it, so what needs one stays with it.
  auto keep_helpers = [&]() {
    for (bool moved = true; moved;) {
      moved = false;
      for (Fn* f : order) {
        if (f->status != "converted" && f->status != "matched") continue;
        for (const std::string& name : f->calls) {
          const Fn* callee = by_name.at(name);
          if (callee->local && callee->status == "wrapped") {
            f->status = "wrapped";
            f->reason = "it calls `" + name + "`, which is private to its file and stays there";
            f->fix = "Bring that helper over first.";
            f->lines.clear();
            f->helpers.clear();
            moved = true;
          }
        }
      }
    }
  };
  keep_helpers();

  // Everything out goes through the checker. What it won't take stays behind its interface, with what it said.
  std::string leaf = args.module.substr(args.module.rfind('.') + 1);
  fs::path dir(args.out);
  std::error_code made;
  fs::create_directories(dir, made);
  fs::path out_path = dir / (leaf + ".mol");
  fs::path stub_path = dir / "stubs.mol";
  auto write_out = [&]() {
    for (size_t round = 0; round <= order.size(); round += 1) {
      std::string stubs;
      result.mol = render(args.module, names, reader, order, stubs);
      std::ofstream(out_path, std::ios::binary) << result.mol;
      std::ofstream(stub_path, std::ios::binary) << stubs;
      // melt writes the plain conversions it has always written, and this says what each of them does.
      if (rewrite_numbers(out_path.string()) != 0) {
        std::ifstream again(out_path, std::ios::binary);
        std::stringstream text;
        text << again.rdbuf();
        result.mol = text.str();
      }
      Project project;
      Diagnostics diags;
      if (load_project({out_path.string()}, project, diags)) check_project(project, diags);
      diags.sort();
      if (diags.empty()) break;
      bool moved = false;
      for (const Diagnostic& d : diags.all()) {
        bool in_stubs = base_name(project.files[static_cast<size_t>(d.span.file)].path) == "stubs.mol";
        // A const that won't check takes only what reads it.
        for (Const& c : reader.consts) {
          if (in_stubs || !c.bad.empty() || d.span.line < c.first_line || d.span.line >= c.last_line) continue;
          c.bad = std::string("Molten won't take it, ") + catalog_entry(d.code).name + ": " + d.message;
          moved = true;
          for (Fn* f : order) {
            if ((f->status != "converted" && f->status != "matched") || f->reads.count(c.name) == 0) continue;
            f->status = "wrapped";
            f->reason = "it reads `" + c.name + "`, and " + c.bad;
            f->fix = "Give that const a plain value.";
            f->lines.clear();
            f->helpers.clear();
          }
        }
        for (Fn* f : order) {
          if ((f->status == "wrapped" || f->status == "outside") != in_stubs || d.span.line < f->first_line || d.span.line >= f->last_line) continue;
          std::string said = std::string(catalog_entry(d.code).name) + ": " + d.message;
          if (f->status == "wrapped" || f->status == "outside") {
            f->status = "refused";
            f->reason = "its interface doesn't check, " + said;
            f->fix = "Give it plain types.";
            moved = true;
          } else if (f->status != "refused") {
            f->status = "wrapped";
            f->reason = "Molten won't take it, " + said;
            f->fix = "See that diagnostic.";
            f->lines.clear();
            f->helpers.clear();
            moved = true;
          }
        }
      }
      if (!moved) {
        const Diagnostic& d = diags.all().front();
        result.error = "melt wrote a file that doesn't check, line " + std::to_string(d.span.line) + ": " + d.message;
        result.error_code = Code::MOL0610;
        return false;
      }
    }
    return true;
  };
  if (!write_out()) return result;

  if (args.verify) {
    bool any_ts = false, any_cpp = false;
    for (const Fn* f : order) {
      if (f->status != "converted" && f->status != "matched") continue;
      (f->ts ? any_ts : any_cpp) = true;
    }
    for (bool ts : {false, true}) {
      if (!(ts ? any_ts : any_cpp)) continue;
      std::string missing = check_needs(ts);
      if (!missing.empty()) {
        result.error = "melt runs what it converts against its source, and there's " + missing + ": pass --no-verify, and the report says so";
        return result;
      }
    }
    CheckJob job;
    job.inputs = args.inputs;
    job.include_dirs = args.include_dirs;
    job.module = args.module;
    job.mol = out_path.string();
    job.work = (dir / (leaf + ".check")).string();
    std::set<std::string> known;
    for (const TypeDecl& d : reader.types) {
      if (!d.bad.empty() || !known.insert(d.name).second) continue;
      CheckType t;
      t.name = d.name;
      t.values = d.values;
      for (const Field& q : d.fields) t.fields.push_back({q.name, q.type});
      job.types.push_back(t);
    }
    std::vector<Fn*> run;
    for (Fn* f : order) {
      if (f->status != "converted" && f->status != "matched") continue;
      std::set<const Fn*> seen;
      std::vector<const Fn*> walk = {f};
      std::string held;
      bool loops = false;
      while (!walk.empty()) {  // What it calls has to be here too, so the melted side can link.
        const Fn* g = walk.back();
        walk.pop_back();
        if (!seen.insert(g).second) continue;
        loops = loops || g->loops;
        if (g->status != "converted" && g->status != "matched") held = g->name;
        for (const std::string& name : g->calls) walk.push_back(by_name.at(name));
      }
      CheckFn c;
      c.name = f->name;
      c.scope = f->scope;
      c.file = static_cast<size_t>(std::find(names.begin(), names.end(), f->file) - names.begin());
      c.ts = f->ts;
      c.loops = loops;
      for (const auto& p : f->params) {
        c.params.push_back({p.name, p.type});
        c.sources.push_back(p.source);
      }
      c.returns = f->returns;
      if (!held.empty()) c.not_run = "it calls `" + held + "`, which stays wrapped";
      job.fns.push_back(c);
      run.push_back(f);
    }
    check_functions(job);
    bool differs = false;
    for (size_t k = 0; k < run.size(); k += 1) {
      Fn* f = run[k];
      f->checked = job.fns[k].inputs;
      f->not_run = job.fns[k].not_run;
      if (job.fns[k].differs.empty()) continue;
      differs = true;
      f->status = "wrapped";
      f->reason = job.fns[k].differs;
      f->fix = "Convert it by hand, or tell melt the rule it missed.";
      f->lines.clear();
      f->helpers.clear();
      f->checked = 0;
    }
    if (differs) {
      keep_helpers();
      if (!write_out()) return result;
    }
  }

  std::map<std::string, int> counts;
  for (const Fn* f : order) counts[f->status] += 1;
  result.path = out_path.string();
  result.json = report_json(args.module, names, order, reader, counts, args.verify);
  std::ofstream(dir / (leaf + ".melt.json"), std::ios::binary) << result.json;
  result.summary = args.module + ": " + std::to_string(counts["matched"]) + " matched, " + std::to_string(counts["converted"]) + " converted, " + std::to_string(counts["wrapped"]) + " wrapped, " + std::to_string(counts["refused"]) + " refused";
  if (!args.verify) {
    result.summary += " Not checked against its source: --no-verify.";
  } else {
    int ran = 0, missed = 0;
    for (const Fn* f : order) {
      ran += f->checked > 0;
      missed += !f->not_run.empty();
    }
    if (ran + missed > 0) result.summary += " Checked against its source: " + std::to_string(ran) + (missed > 0 ? ", not run: " + std::to_string(missed) : "") + ".";
  }
  for (const Fn* f : order) {
    if (f->status != "refused") continue;
    Span span;
    span.line = f->line;
    span.col = 1;
    result.refused.push_back({Code::MOL0609, span, f->name + ": " + f->reason + ". " + f->fix});
    result.refused_files.push_back(f->file);
  }
  return result;
}

}  // namespace molten
