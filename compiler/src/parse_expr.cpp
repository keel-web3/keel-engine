// Expressions. Binding, loosest first: or, and, comparison and `in`, |, xor, &, shifts, + -, * /, unary, ^, postfix.
#include "lexer.hpp"
#include "parser_impl.hpp"

namespace molten {

namespace {

struct Level {
  const char* ops[3];
};

// Index 0 is loosest. compare() sits between `and` and `|`.
const Level kLevels[] = {
    {{"or", nullptr, nullptr}},
    {{"and", nullptr, nullptr}},
    {{nullptr, nullptr, nullptr}},  // compare
    {{"|", nullptr, nullptr}},
    {{"xor", nullptr, nullptr}},
    {{"&", nullptr, nullptr}},
    {{"<<", ">>", nullptr}},
    {{"+", "-", nullptr}},
    {{"*", "/", nullptr}},
};
const int kLevelCount = 9;

struct Banned {
  const char* text;
  const char* use;
};

const Banned kBannedOps[] = {
    {"&&", "and"}, {"||", "or"}, {"===", "=="}, {"!==", "!="}, {"%", "wrap(a, n)"}, {"**", "^"},
    {"~", "xor"},  {"?.", "an `if x != none` guard"}, {"::", "."}, {"++", "x = x + 1"}, {"--", "x = x - 1"},
};

}  // namespace

ExprP Parser::make(EK kind, const Span& span, std::string text) {
  auto e = std::make_unique<Expr>();
  e->kind = kind;
  e->span = span;
  e->text = std::move(text);
  return e;
}

ExprP Parser::expression() {
  ExprP e = binary_level(0);
  if (cur().kind == Tok::Punct) {
    for (const Banned& b : kBannedOps) {
      if (cur().text == b.text) fail(Code::MOL0112, cur().span, std::string("`") + b.text + "` isn't Molten: use " + b.use);
    }
  }
  return e;
}

ExprP Parser::binary_level(int level) {
  if (level == kLevelCount) return unary();
  if (level == kCompareLevel) return compare();
  ExprP left = binary_level(level + 1);
  while (true) {
    const char* matched = nullptr;
    for (const char* op : kLevels[level].ops) {
      if (op != nullptr && is(op)) matched = op;
    }
    if (matched == nullptr) break;
    if (cur().kind == Tok::Punct) {
      for (const Banned& b : kBannedOps) {
        if (cur().text == b.text) fail(Code::MOL0112, cur().span, std::string("`") + b.text + "` isn't Molten: use " + b.use);
      }
    }
    advance();
    ExprP right = binary_level(level + 1);
    ExprP e = make(EK::Binary, join(left->span, right->span), matched);
    e->kids.push_back(std::move(left));
    e->kids.push_back(std::move(right));
    left = std::move(e);
  }
  return left;
}

ExprP Parser::compare() {
  ExprP left = binary_level(kCompareLevel + 1);
  static const char* const ops[] = {"==", "!=", "<=", ">=", "<", ">"};
  if (is_word("in")) {
    advance();
    ExprP low = binary_level(kCompareLevel + 1);
    expect("..", "a range is low..high");
    ExprP high = binary_level(kCompareLevel + 1);
    ExprP e = make(EK::InRange, join(left->span, high->span));
    e->kids.push_back(std::move(left));
    e->kids.push_back(std::move(low));
    e->kids.push_back(std::move(high));
    return e;
  }
  for (const char* op : ops) {
    if (!is(op)) continue;
    advance();
    ExprP right = binary_level(kCompareLevel + 1);
    for (const char* again : ops) {
      if (is(again)) fail(Code::MOL0110, cur().span, "comparisons don't chain: use `and` between them");
    }
    ExprP e = make(EK::Binary, join(left->span, right->span), op);
    e->kids.push_back(std::move(left));
    e->kids.push_back(std::move(right));
    return e;
  }
  return left;
}

ExprP Parser::unary() {
  if (is("-") || is("!")) {
    Span span = cur().span;
    std::string op = cur().text;
    advance();
    ExprP x = unary();
    ExprP e = make(EK::Unary, join(span, x->span), op);
    e->kids.push_back(std::move(x));
    return e;
  }
  return power();
}

ExprP Parser::power() {
  ExprP left = postfix();
  if (!is("^")) return left;
  advance();
  ExprP right = unary();
  ExprP e = make(EK::Binary, join(left->span, right->span), "^");
  e->kids.push_back(std::move(left));
  e->kids.push_back(std::move(right));
  return e;
}

ExprP Parser::postfix() {
  ExprP e = primary();
  while (true) {
    if (is(".")) {
      advance();
      Span span = cur().span;
      std::string name = expect_ident("a field name after `.`");
      ExprP f = make(EK::Field, join(e->span, span), name);
      f->kids.push_back(std::move(e));
      e = std::move(f);
    } else if (is("[")) {
      advance();
      ExprP index = expression();
      Span span = cur().span;
      expect("]", "an index closes with ]");
      ExprP ix = make(EK::Index, join(e->span, span));
      ix->kids.push_back(std::move(e));
      ix->kids.push_back(std::move(index));
      e = std::move(ix);
    } else if (is("(")) {
      advance();
      ExprP call = make(EK::Call, e->span);
      call->kids.push_back(std::move(e));
      call_args(*call);
      call->span = join(call->span, prev().span);
      e = std::move(call);
    } else {
      return e;
    }
  }
}

void Parser::call_args(Expr& call) {
  // The opening bracket is already consumed.
  while (!is(")")) {
    std::string name;
    if (cur().kind == Tok::Ident && next_token().text == "=>") {
      Span span = cur().span;
      ExprP arrow = make(EK::Arrow, span);
      arrow->bind = cur().text;
      advance();
      advance();
      if (is("{")) fail(Code::MOL0116, cur().span, "a query test is one expression, not a block");
      arrow->kids.push_back(expression());
      arrow->span = join(span, arrow->kids[0]->span);
      call.kids.push_back(std::move(arrow));
      call.arg_names.emplace_back();
      call.arg_mut.push_back(false);
    } else {
      if (cur().kind == Tok::Ident && next_token().text == ":") {
        name = cur().text;
        advance();
        advance();
      }
      // `mut` is a word only here and before a parameter, so it needs a name after it.
      bool is_mut = is_word("mut") && next_token().kind == Tok::Ident;
      if (is_mut) advance();
      call.kids.push_back(expression());
      call.arg_names.push_back(name);
      call.arg_mut.push_back(is_mut);
    }
    if (!accept(",")) break;
  }
  expect(")", "a call closes with )");
}

ExprP Parser::if_expr() {
  Span span = cur().span;
  advance();
  ExprP e = make(EK::If, span);
  e->kids.push_back(expression());
  expect("{", "an if expression is `if c { a } else { b }`");
  e->kids.push_back(expression());
  expect("}", "an if expression holds one expression");
  if (!accept_word("else")) fail(Code::MOL0110, cur().span, "an if expression needs an else");
  if (is_word("if")) {
    e->kids.push_back(if_expr());
  } else {
    expect("{", "an if expression is `if c { a } else { b }`");
    e->kids.push_back(expression());
    expect("}", "an if expression holds one expression");
  }
  e->span = join(span, prev().span);
  return e;
}

ExprP Parser::fold(const Token& word) {
  // The name and the opening bracket are already consumed.
  ExprP e = make(EK::Fold, word.span, word.text);
  e->bind = expect_ident("the loop name in this fold");
  if (!accept_word("in")) fail(Code::MOL0110, cur().span, "a fold reads `sum(i in 0..n, value)`");
  e->kids.push_back(binary_level(kCompareLevel + 1));
  expect("..", "a range is low..high");
  e->kids.push_back(binary_level(kCompareLevel + 1));
  expect(",", "a fold reads `sum(i in 0..n, value)`");
  ExprP start;
  if (word.text == "fold") {
    e->acc = expect_ident("the name of what's carried, as in `fold(i in 0..n, s = start, next)`");
    expect("=", "a fold reads `fold(i in 0..n, s = start, next)`");
    start = expression();
    expect(",", "a fold reads `fold(i in 0..n, s = start, next)`");
  }
  e->kids.push_back(expression());
  if (start) e->kids.push_back(std::move(start));
  expect(")", "a call closes with )");
  e->span = join(word.span, prev().span);
  return e;
}

void Parser::interpolate(Expr& e) {
  const std::string& s = e.text;
  for (size_t i = 1; i + 1 < s.size(); i += 1) {
    if (s[i] == '\\') {
      i += 1;
      continue;
    }
    if (s[i] != '{') continue;
    size_t close = i + 1;
    int depth = 1;
    while (close + 1 < s.size()) {
      if (s[close] == '{') depth += 1;
      if (s[close] == '}') {
        depth -= 1;
        if (depth == 0) break;
      }
      close += 1;
    }
    Span at = e.span;
    at.col += static_cast<int>(i);
    at.end_col = at.col + 1;
    if (depth != 0 || close + 1 >= s.size()) fail(Code::MOL0107, at, "this { has no matching }");
    std::string inner = s.substr(i + 1, close - i - 1);
    Diagnostics private_diags;
    Lexed lexed = lex(inner, file_, private_diags, e.span.line, at.col + 1);
    ExprP part;
    if (!lexed.failed) {
      Parser sub(std::move(lexed), file_, private_diags);
      try {
        if (!sub.at_end()) part = sub.expression();
        if (part && !sub.at_end()) part = nullptr;
      } catch (const ParseStop&) {
        part = nullptr;
      }
    }
    if (!part) fail(Code::MOL0107, at, "`{" + inner + "}` isn't one expression");
    e.parts.push_back(std::move(part));
    i = close;
  }
}

ExprP Parser::primary() {
  const Token t = cur();
  switch (t.kind) {
    case Tok::Int:
      advance();
      return make(EK::Int, t.span, t.text);
    case Tok::Float:
      advance();
      return make(EK::Float, t.span, t.text);
    case Tok::Str: {
      advance();
      ExprP e = make(EK::Str, t.span, t.text);
      interpolate(*e);
      return e;
    }
    case Tok::Ident:
      break;
    case Tok::Punct:
      if (t.text == "(") {
        advance();
        ExprP e = make(EK::Paren, t.span);
        e->kids.push_back(expression());
        expect(")", "a bracket closes with )");
        e->span = join(t.span, prev().span);
        return e;
      }
      if (t.text == "[") fail(Code::MOL0111, t.span, "array literals aren't Molten: use `zeros` or a list from a fn");
      for (const Banned& b : kBannedOps) {
        if (t.text == b.text) fail(Code::MOL0112, t.span, std::string("`") + b.text + "` isn't Molten: use " + b.use);
      }
      unexpected("an expression");
    default:
      unexpected("an expression");
  }
  reject_unsupported_word();
  if (t.text == "if") return if_expr();
  if (t.text == "true" || t.text == "false") {
    advance();
    return make(EK::Bool, t.span, t.text);
  }
  if (t.text == "none") {
    advance();
    return make(EK::None, t.span, t.text);
  }
  if (t.text == "self") {
    advance();
    return make(EK::Self, t.span, t.text);
  }
  if (t.text == "else" || t.text == "in" || t.text == "and" || t.text == "or" || t.text == "xor") unexpected("an expression");
  advance();
  if ((t.text == "sum" || t.text == "product" || t.text == "list" || t.text == "join" || t.text == "least" || t.text == "most" || t.text == "fold") && is("(")) {
    advance();
    return fold(t);
  }
  return make(EK::Name, t.span, t.text);
}

}  // namespace molten
