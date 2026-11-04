// The parser's shared state. Its methods live in parse_expr, parse_stmt and parse_decl.
#pragma once
#include <string>

#include "ast.hpp"
#include "diag.hpp"
#include "token.hpp"

namespace molten {

struct ParseStop {};

inline constexpr int kCompareLevel = 2;  // Where comparison sits in binary_level.

// Where a member is being parsed, which decides what's allowed.
enum class Scope { Top, Target, Kind, Recipe, Space, State, Screen, Table, Theme, Widget };

class Parser {
 public:
  Parser(Lexed lexed, int file, Diagnostics& diags) : lexed_(std::move(lexed)), file_(file), diags_(diags) {}

  std::unique_ptr<Module> module();
  ExprP expression();
  bool at_end() const { return cur().kind == Tok::End || cur().kind == Tok::Newline; }

 private:
  // Tokens.
  const Token& cur() const { return lexed_.tokens[pos_]; }
  const Token& next_token() const;
  const Token& prev() const { return lexed_.tokens[pos_ > 0 ? pos_ - 1 : 0]; }
  const Token& peek(size_t ahead) const { return lexed_.tokens[pos_ + ahead < lexed_.tokens.size() ? pos_ + ahead : lexed_.tokens.size() - 1]; }
  void advance();
  bool is(const char* text) const;
  bool is_word(const char* word) const;
  bool accept(const char* text);
  bool accept_word(const char* word);
  void expect(const char* text, const char* where);
  std::string expect_ident(const char* what);
  std::string dotted_name(const char* what);
  void skip_newlines();
  void end_line();
  [[noreturn]] void fail(Code code, const Span& span, const std::string& message);
  [[noreturn]] void unexpected(const std::string& wanted);
  void reject_unsupported_word();

  // Comments.
  void open_item(Trivia& t);
  void close_item(Trivia& t);
  void take_closing(std::vector<Comment>& closing);

  // Expressions.
  ExprP binary_level(int level);
  ExprP compare();
  ExprP unary();
  ExprP power();
  ExprP postfix();
  ExprP primary();
  ExprP if_expr();
  ExprP number_or_string();
  void interpolate(Expr& e);
  void call_args(Expr& call);
  ExprP fold(const Token& word);
  ExprP make(EK kind, const Span& span, std::string text = "");

  // Statements.
  void block(Block& out);
  StmtP statement();
  StmtP if_stmt();
  void field_inits(std::vector<FieldInit>& out);

  // Declarations.
  TypeRefP type_ref();
  void params(Decl& d, bool types_required);
  DeclP declaration(Scope scope);
  // One declaration, or a group of them under one weight: `extra { ... }`. Members of a group go straight into `out`.
  void declarations(Scope scope, std::vector<DeclP>& out);

  // Weight words. The one place their spelling lives: a level (core, faithful, close, loose, extra) then `need`, at the
  // start of a declaration only. Anywhere else they're plain names.
  struct Mark {
    int weight = -1;
    bool need = false;
    Span span;
  };
  size_t mark_length() const;              // How many tokens the leading words take here, or 0.
  bool mark_here(bool group_ok) const;     // Leading words that start a declaration (or a group, where one may go).
  Mark take_mark();
  DeclP top_keyword(const std::string& word, bool stub);
  DeclP member_keyword(const std::string& word, Scope scope);
  void members(Decl& d, Scope scope);
  DeclP make_decl(DK kind);
  DeclP fn_decl(bool stub, bool shader = false);
  DeclP type_decl(bool stub);
  DeclP const_decl(bool stub);
  DeclP event_decl();
  DeclP face_decl();
  DeclP block_decl(DK kind, Scope scope);
  DeclP screen_decl();
  DeclP vector_decl();
  DeclP rule_decl();
  DeclP on_decl();
  DeclP draw_decl(DK kind);
  DeclP home_decl();
  DeclP spawn_decl();
  DeclP action_decl();
  DeclP table_decl(DK kind);
  DeclP button_decl();
  DeclP widget_decl(const std::string& word);
  DeclP keep_decl();
  DeclP named_value(DK kind);
  bool override_here() const;
  DeclP override_decl();
  void clauses(Decl& d);

  Lexed lexed_;
  size_t pos_ = 0;
  size_t comment_ = 0;
  int groups_ = 0;
  int file_;
  Diagnostics& diags_;
};

}  // namespace molten
