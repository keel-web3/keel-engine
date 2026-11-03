#include "lexer.hpp"

#include <cctype>

namespace molten {

namespace {

bool ident_start(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool ident_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool digit(char c) { return std::isdigit(static_cast<unsigned char>(c)); }

class Lexer {
 public:
  Lexer(const std::string& text, int file, Diagnostics& diags, int line, int col)
      : s_(text), file_(file), diags_(diags), line_(line), col_(col), line_start_(true) {}

  Lexed run() {
    while (!at_end() && !out_.failed) step();
    Token end;
    end.kind = Tok::End;
    end.span = here(0);
    if (!out_.tokens.empty() && out_.tokens.back().kind != Tok::Newline) {
      Token nl;
      nl.kind = Tok::Newline;
      nl.span = end.span;
      out_.tokens.push_back(nl);
    }
    out_.tokens.push_back(end);
    return std::move(out_);
  }

 private:
  bool at_end() const { return i_ >= s_.size(); }
  char peek(size_t n = 0) const { return i_ + n < s_.size() ? s_[i_ + n] : '\0'; }

  Span here(int width) const {
    Span sp;
    sp.file = file_;
    sp.line = sp.end_line = line_;
    sp.col = col_;
    sp.end_col = col_ + width;
    return sp;
  }

  void advance(size_t n = 1) {
    i_ += n;
    col_ += static_cast<int>(n);
  }

  void fail(Code code, const Span& span, const std::string& message) {
    diags_.add(code, span, message);
    out_.failed = true;
  }

  void push(Tok kind, size_t length) {
    Token t;
    t.kind = kind;
    t.text = s_.substr(i_, length);
    t.span = here(static_cast<int>(length));
    t.blank_before = blank_;
    blank_ = false;
    out_.tokens.push_back(t);
    advance(length);
    line_start_ = false;
  }

  void newline() {
    if (depth_ == 0 && !out_.tokens.empty() && out_.tokens.back().kind != Tok::Newline) {
      Token t;
      t.kind = Tok::Newline;
      t.span = here(1);
      out_.tokens.push_back(t);
    }
    if (line_start_) blank_ = true;
    i_ += 1;
    line_ += 1;
    col_ = 1;
    line_start_ = true;
  }

  void comment() {
    if (depth_ > 0) return fail(Code::MOL0105, here(2), "a comment can't sit inside ( ) or [ ]");
    size_t end = s_.find('\n', i_);
    if (end == std::string::npos) end = s_.size();
    size_t length = end - i_;
    Comment c;
    c.text = s_.substr(i_, length);
    while (!c.text.empty() && (c.text.back() == ' ' || c.text.back() == '\r')) c.text.pop_back();
    c.line = line_;
    c.own_line = line_start_;
    c.blank_before = blank_;
    out_.comments.push_back(c);
    blank_ = false;
    line_start_ = false;
    advance(length);
  }

  // Where a machine's name goes: after `target`, after `keep`, and after the comma of a keep list, which reads
  // `keep NAME COUNT, NAME COUNT`, so the tokens back to `keep` alternate a count and a name.
  bool machine_named_here() const {
    const std::vector<Token>& t = out_.tokens;
    auto word = [&](size_t i, const char* w) { return t[i].kind == Tok::Ident && t[i].text == w; };
    if (t.empty()) return false;
    if (word(t.size() - 1, "target") || word(t.size() - 1, "keep")) return true;
    for (size_t i = t.size(); i >= 3; i -= 3) {
      if (!(t[i - 1].kind == Tok::Punct && t[i - 1].text == ",") || t[i - 2].kind != Tok::Int || t[i - 3].kind != Tok::Ident) return false;
      if (i >= 4 && word(i - 4, "keep")) return true;
    }
    return false;
  }

  void number() {
    size_t n = 0;
    Tok kind = Tok::Int;
    if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
      n = 2;
      while (std::isxdigit(static_cast<unsigned char>(peek(n)))) n += 1;
      if (n == 2) return fail(Code::MOL0103, here(2), "0x needs hex digits after it");
    } else {
      if (peek() == '0' && digit(peek(1))) return fail(Code::MOL0328, here(2), "a number can't start with a 0 here: C reads it as octal and other languages don't");
      while (digit(peek(n))) n += 1;
      if (peek(n) == '.' && digit(peek(n + 1))) {
        kind = Tok::Float;
        n += 1;
        while (digit(peek(n))) n += 1;
      }
      if (peek(n) == 'e' || peek(n) == 'E') {
        size_t m = n + 1;
        if (peek(m) == '+' || peek(m) == '-') m += 1;
        if (digit(peek(m))) {
          kind = Tok::Float;
          n = m;
          while (digit(peek(n))) n += 1;
        }
      }
    }
    if (ident_char(peek(n))) {
      size_t m = n;
      while (ident_char(peek(m))) m += 1;
      // A console may start with a digit, as `target 3ds` and `keep 3ds 2, new3ds 2` do.
      if (machine_named_here()) return push(Tok::Ident, m);
      return fail(Code::MOL0103, here(static_cast<int>(m)), "`" + s_.substr(i_, m) + "` isn't a number");
    }
    push(kind, n);
  }

  void string() {
    size_t n = 1;
    while (true) {
      char c = peek(n);
      if (c == '\0' || c == '\n') return fail(Code::MOL0102, here(static_cast<int>(n)), "this string has no closing quote");
      if (c == '\\') {
        n += 2;
        continue;
      }
      n += 1;
      if (c == '"') break;
    }
    push(Tok::Str, n);
  }

  void punct() {
    static const char* const three[] = {"===", "!==", "<<=", ">>="};
    static const char* const two[] = {"->", "=>", "==", "!=", "<=", ">=", "<<", ">>", "..", "&&", "||", "+=", "-=", "*=", "/=", "++", "--", "**", "::", "?."};
    for (const char* p : three) {
      if (s_.compare(i_, 3, p) == 0) return push(Tok::Punct, 3);
    }
    for (const char* p : two) {
      if (s_.compare(i_, 2, p) == 0) return push(Tok::Punct, 2);
    }
    char c = peek();
    static const std::string single = "(){}[]<>=+-*/^&|!?.,:%~";
    if (single.find(c) == std::string::npos) {
      return fail(Code::MOL0101, here(1), std::string("`") + c + "` isn't part of Molten here");
    }
    if (c == '(' || c == '[') depth_ += 1;
    if ((c == ')' || c == ']') && depth_ > 0) depth_ -= 1;
    push(Tok::Punct, 1);
  }

  void step() {
    char c = peek();
    if (c == '\n') return newline();
    if (c == ' ' || c == '\t' || c == '\r') return advance();
    if (c == '/' && peek(1) == '/') return comment();
    if (c == '/' && peek(1) == '*') return fail(Code::MOL0106, here(2), "use // comments");
    if (c == ';') {
      // Allowed only as the size separator of an array type, which is always inside [ ].
      if (depth_ > 0) return push(Tok::Punct, 1);
      return fail(Code::MOL0104, here(1), "`;` joins two statements");
    }
    if (ident_start(c)) {
      size_t n = 0;
      while (ident_char(peek(n))) n += 1;
      return push(Tok::Ident, n);
    }
    if (digit(c)) return number();
    if (c == '"') return string();
    punct();
  }

  const std::string& s_;
  int file_;
  Diagnostics& diags_;
  size_t i_ = 0;
  int line_;
  int col_;
  int depth_ = 0;
  bool line_start_;
  bool blank_ = false;
  Lexed out_;
};

}  // namespace

Lexed lex(const std::string& text, int file, Diagnostics& diags, int line, int col) {
  return Lexer(text, file, diags, line, col).run();
}

}  // namespace molten
