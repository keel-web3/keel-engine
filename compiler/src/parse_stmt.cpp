// Statements inside fn, rule, on and action bodies.
#include "parser_impl.hpp"

namespace molten {

void Parser::block(Block& out) {
  expect("{", "a block opens with {");
  skip_newlines();
  while (!is("}")) {
    if (cur().kind == Tok::End) fail(Code::MOL0118, cur().span, "the file ended inside a block");
    out.stmts.push_back(statement());
  }
  take_closing(out.closing);
  advance();
}

void Parser::field_inits(std::vector<FieldInit>& out) {
  expect("{", "fields open with {");
  skip_newlines();
  while (!is("}")) {
    FieldInit f;
    f.span = cur().span;
    f.name = expect_ident("a field name");
    if (accept(":")) f.value = expression();
    out.push_back(std::move(f));
    skip_newlines();
    if (!accept(",")) break;
    skip_newlines();
  }
  expect("}", "fields close with }");
}

StmtP Parser::if_stmt() {
  auto s = std::make_unique<Stmt>();
  s->kind = SK::If;
  s->span = cur().span;
  advance();
  s->a = expression();
  block(s->then_block);
  if (accept_word("else")) {
    s->has_else = true;
    if (is_word("if")) {
      s->else_is_if = true;
      s->else_block.stmts.push_back(if_stmt());
    } else {
      block(s->else_block);
    }
  }
  return s;
}

StmtP Parser::statement() {
  Trivia trivia;
  open_item(trivia);
  StmtP s;
  const Token t = cur();
  reject_unsupported_word();
  if (t.kind == Tok::Ident && t.text == "var") fail(Code::MOL0111, t.span, "`var` is a stored field: declare it on a kind, state or screen");
  if (t.kind == Tok::Ident && t.text == "if") {
    s = if_stmt();
  } else {
    s = std::make_unique<Stmt>();
    s->span = t.span;
    if (t.kind == Tok::Ident && t.text == "let") {
      advance();
      s->kind = SK::Let;
      s->span = cur().span;
      s->name = expect_ident("a name after let");
      expect("=", "let reads `let name = value`");
      s->a = expression();
    } else if (t.kind == Tok::Ident && t.text == "return") {
      advance();
      s->kind = SK::Return;
      s->a = expression();
    } else if (t.kind == Tok::Ident && t.text == "for") {
      advance();
      s->kind = SK::For;
      s->name = expect_ident("a name after for");
      if (!accept_word("in")) fail(Code::MOL0110, cur().span, "for reads `for x in list { ... }`");
      s->a = expression();
      block(s->then_block);
    } else if (t.kind == Tok::Ident && t.text == "send") {
      advance();
      s->kind = SK::Send;
      s->a = postfix();
      s->span = cur().span;
      s->name = expect_ident("the event name after the send target");
      field_inits(s->fields);
    } else if (t.kind == Tok::Ident && t.text == "lose") {
      advance();
      s->kind = SK::Lose;
      s->a = postfix();
    } else if (t.kind == Tok::Ident && t.text == "spawn") {
      advance();
      s->kind = SK::Spawn;
      s->span = cur().span;
      s->name = expect_ident("the kind to spawn");
      field_inits(s->fields);
    } else if (t.kind == Tok::Ident && t.text == "end" && (next_token().kind == Tok::Newline || next_token().text == "}")) {
      advance();
      s->kind = SK::End;
    } else {
      ExprP left = expression();
      static const char* const compound[] = {"+=", "-=", "*=", "/=", "<<=", ">>="};
      for (const char* op : compound) {
        if (is(op)) fail(Code::MOL0112, cur().span, std::string("`") + op + "` isn't Molten: write `x = x + y`");
      }
      if (!accept("=")) fail(Code::MOL0115, left->span, "this line has no effect");
      s->kind = SK::Assign;
      s->span = left->span;
      s->a = std::move(left);
      s->b = expression();
    }
  }
  static_cast<Trivia&>(*s) = std::move(trivia);
  close_item(*s);
  end_line();
  return s;
}

}  // namespace molten
