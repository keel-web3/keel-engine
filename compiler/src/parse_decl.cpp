// The token helpers, comment handling, and top-level declarations.
#include <set>

#include "lexer.hpp"
#include "parser.hpp"
#include "parser_impl.hpp"
#include "weights.hpp"

namespace molten {

namespace {

const std::set<std::string> kUnsupported = {
    "class",  "extends", "implements", "interface", "async",  "await",  "import", "export", "function", "while",
    "loop",   "match",   "switch",     "case",      "try",    "catch",  "throw",  "new",    "enum",     "struct",
    "public", "private", "static",     "null",      "undefined", "this", "super", "yield",  "break",    "continue",
    "goto",   "macro",   "template",   "trait",     "impl",   "lambda",
};

}  // namespace

const Token& Parser::next_token() const {
  size_t i = pos_ + 1 < lexed_.tokens.size() ? pos_ + 1 : pos_;
  return lexed_.tokens[i];
}

void Parser::advance() {
  if (pos_ + 1 < lexed_.tokens.size()) pos_ += 1;
}

bool Parser::is(const char* text) const {
  return (cur().kind == Tok::Punct || cur().kind == Tok::Ident) && cur().text == text;
}

bool Parser::is_word(const char* word) const { return cur().kind == Tok::Ident && cur().text == word; }

bool Parser::accept(const char* text) {
  if (!is(text)) return false;
  advance();
  return true;
}

bool Parser::accept_word(const char* word) {
  if (!is_word(word)) return false;
  advance();
  return true;
}

void Parser::fail(Code code, const Span& span, const std::string& message) {
  diags_.add(code, span, message);
  throw ParseStop{};
}

void Parser::unexpected(const std::string& wanted) {
  if (cur().kind == Tok::End) fail(Code::MOL0118, cur().span, "the file ended where " + wanted + " should be");
  std::string got = cur().kind == Tok::Newline ? "the end of the line" : "`" + cur().text + "`";
  fail(Code::MOL0110, cur().span, "expected " + wanted + ", found " + got);
}

void Parser::reject_unsupported_word() {
  if (cur().kind == Tok::Ident && kUnsupported.count(cur().text) != 0) {
    fail(Code::MOL0111, cur().span, "`" + cur().text + "` isn't Molten");
  }
}

void Parser::expect(const char* text, const char* where) {
  if (is(text)) {
    advance();
    return;
  }
  if (cur().kind == Tok::End) fail(Code::MOL0118, cur().span, std::string("the file ended: ") + where);
  std::string got = cur().kind == Tok::Newline ? "the end of the line" : "`" + cur().text + "`";
  fail(Code::MOL0110, cur().span, std::string(where) + ", found " + got);
}

std::string Parser::expect_ident(const char* what) {
  reject_unsupported_word();
  static const std::set<std::string> reserved = {"if", "else", "in", "and", "or", "xor", "true", "false", "none", "self"};
  if (cur().kind != Tok::Ident || reserved.count(cur().text) != 0) unexpected(what);
  std::string name = cur().text;
  advance();
  return name;
}

std::string Parser::dotted_name(const char* what) {
  std::string name = expect_ident(what);
  while (is(".")) {
    advance();
    name += "." + expect_ident(what);
  }
  return name;
}

void Parser::skip_newlines() {
  while (cur().kind == Tok::Newline) advance();
}

void Parser::end_line() {
  if (cur().kind == Tok::Newline) {
    skip_newlines();
    return;
  }
  if (cur().kind == Tok::End || is("}")) return;
  unexpected("the end of the line");
}

void Parser::open_item(Trivia& t) {
  int line = cur().span.line;
  while (comment_ < lexed_.comments.size() && lexed_.comments[comment_].line < line) {
    t.leading.push_back(lexed_.comments[comment_]);
    comment_ += 1;
  }
  t.blank_before = t.leading.empty() ? cur().blank_before : t.leading[0].blank_before;
  t.blank_after_comments = !t.leading.empty() && cur().blank_before;
}

void Parser::close_item(Trivia& t) {
  int line = prev().span.end_line;
  if (comment_ < lexed_.comments.size() && lexed_.comments[comment_].line == line && !lexed_.comments[comment_].own_line) {
    t.trailing = lexed_.comments[comment_].text;
    comment_ += 1;
  }
}

void Parser::take_closing(std::vector<Comment>& closing) {
  int line = cur().span.line;
  while (comment_ < lexed_.comments.size() && lexed_.comments[comment_].line < line) {
    closing.push_back(lexed_.comments[comment_]);
    comment_ += 1;
  }
}

TypeRefP Parser::type_ref() {
  auto t = std::make_unique<TypeRef>();
  t->span = cur().span;
  if (accept("[")) {
    t->elem = type_ref();
    if (accept(";")) {
      if (cur().kind != Tok::Int) unexpected("the array's length");
      t->size = cur().text;
      advance();
    }
    expect("]", "an array type is [T; n], and a list is [T]");
  } else {
    t->name = expect_ident("a type");
    if ((t->name == "int" || t->name == "real") && accept_word("in")) {
      t->low = binary_level(kCompareLevel + 1);
      expect("..", "a range is low..high");
      if (!is(")") && !is(",") && !is("=") && !is("{") && !is("}")) t->high = binary_level(kCompareLevel + 1);
      // These words mean something only here, so `rule step` and a field called wraps are still fine.
      if (t->name == "real" && accept_word("step")) t->step = binary_level(kCompareLevel + 1);
      if (is_word("wraps") || is_word("saturates")) {
        t->write = cur().text;
        advance();
      }
      if (accept_word("exact")) t->exact = true;
    }
  }
  t->span = join(t->span, prev().span);
  if (accept("?")) t->optional = true;
  return t;
}

void Parser::params(Decl& d, bool types_required) {
  expect("(", "parameters open with (");
  d.has_params = true;
  while (!is(")")) {
    Param p;
    p.span = cur().span;
    p.is_mut = is_word("mut") && next_token().kind == Tok::Ident;
    if (p.is_mut) advance();
    p.name = expect_ident("a parameter name");
    if (accept(":")) {
      p.type = type_ref();
    } else if (types_required) {
      unexpected("`: type` after the parameter name");
    }
    if (d.kind == DK::Recipe) {
      if (accept_word("in")) {
        p.low = binary_level(kCompareLevel + 1);
        expect("..", "a range is low..high");
        p.high = binary_level(kCompareLevel + 1);
      }
      if (accept("=")) p.fallback = binary_level(kCompareLevel + 1);
    }
    d.params.push_back(std::move(p));
    if (!accept(",")) break;
  }
  expect(")", "parameters close with )");
}

DeclP Parser::make_decl(DK kind) {
  auto d = std::make_unique<Decl>();
  d->kind = kind;
  d->span = cur().span;
  return d;
}

DeclP Parser::fn_decl(bool stub, bool shader) {
  DeclP d = make_decl(DK::Fn);
  d->stub = stub;
  d->name = stub ? dotted_name("a fn name") : expect_ident("a fn name");
  d->span = join(d->span, prev().span);
  params(*d, true);
  expect("->", "a fn declares its result: `fn f(x: i32) -> i32`");
  d->ret = type_ref();
  if (shader) {
    d->shader = true;
    if (accept_word("level")) {
      d->level = std::atoi(cur().text.c_str());
      advance();
    }
  }
  if (!stub) block(d->body);
  return d;
}

DeclP Parser::const_decl(bool stub) {
  DeclP d = make_decl(DK::Const);
  d->stub = stub;
  d->name = stub ? dotted_name("a const name") : expect_ident("a const name");
  d->span = join(d->span, prev().span);
  expect(":", "a const declares its type: `const N: i32 = 4`");
  d->type = type_ref();
  if (!stub) {
    expect("=", "a const has a value");
    d->value = expression();
  }
  return d;
}

DeclP Parser::type_decl(bool stub) {
  DeclP d = make_decl(DK::TypeStruct);
  d->stub = stub;
  d->name = expect_ident("a type name");
  d->span = join(d->span, prev().span);
  if (accept("=")) {
    d->kind = DK::TypeEnum;
    // `none` may name a member: where a value of this type is needed, a bare `none` is that member.
    auto member = [&]() -> std::string {
      if (accept_word("none")) return "none";
      return expect_ident("an enum member");
    };
    d->names.push_back(member());
    while (accept("|")) d->names.push_back(member());
    return d;
  }
  if (is("{")) {
    members(*d, Scope::Top);
  } else if (!stub) {
    unexpected("{ fields } or = a | b");
  }
  return d;
}

DeclP Parser::event_decl() {
  DeclP d = make_decl(DK::Event);
  d->name = expect_ident("an event name");
  d->span = join(d->span, prev().span);
  expect("{", "an event lists its fields in { }");
  while (!is("}")) {
    Param p;
    p.span = cur().span;
    p.name = expect_ident("a field name");
    expect(":", "an event field has a type");
    p.type = type_ref();
    d->params.push_back(std::move(p));
    if (!accept(",")) break;
  }
  expect("}", "an event closes with }");
  return d;
}

DeclP Parser::face_decl() {
  DeclP d = make_decl(DK::Face);
  d->name = expect_ident("a face name");
  d->span = join(d->span, prev().span);
  members(*d, Scope::Top);
  return d;
}

DeclP Parser::block_decl(DK kind, Scope scope) {
  DeclP d = make_decl(kind);
  d->name = expect_ident("a name");
  d->span = join(d->span, prev().span);
  if (is("(")) params(*d, true);
  if (kind == DK::Kind || kind == DK::State) d->whole = accept_word("whole");
  if (is_word("from")) {
    // M21: a kind, state or recipe starts from another of its sort and lists only what changes. from.cpp expands it.
    if (kind != DK::Kind && kind != DK::State && kind != DK::Recipe) fail(Code::MOL0601, cur().span, "`from` starts a kind, state or recipe from another, and isn't lowered for anything else");
    advance();
    d->base_span = cur().span;
    d->base = expect_ident("the name it starts from");
    d->base_span = join(d->base_span, prev().span);
  }
  members(*d, scope);
  return d;
}

DeclP Parser::screen_decl() {
  DeclP d = make_decl(DK::Screen);
  d->name = expect_ident("a screen name");
  d->span = join(d->span, prev().span);
  d->whole = accept_word("whole");
  // Where it goes on the UI layer (M17): `on screen ANCHOR`, `on world at V width W`, `on panel "NAME"`, then `size W by H`.
  if (accept_word("on")) {
    static const std::set<std::string> anchors = {"top_left", "top", "top_right", "left", "middle", "right", "bottom_left", "bottom", "bottom_right"};
    d->ui_on = expect_ident("screen, world or panel");
    if (d->ui_on == "screen") {
      if (cur().kind == Tok::Ident && anchors.count(cur().text) != 0) {
        d->ui_anchor = cur().text;
        advance();
      }
    } else if (d->ui_on == "world") {
      if (!accept_word("at")) fail(Code::MOL0110, cur().span, "a world screen says where: `on world at vec3(0, 2, 0) width 3`");
      d->at = expression();
      if (accept_word("width")) d->width = expression();
    } else if (d->ui_on == "panel") {
      if (cur().kind != Tok::Str) unexpected("the panel's name, as `on panel \"monitor\"`");
      d->ui_panel = cur().text;
      advance();
    } else {
      fail(Code::MOL0110, prev().span, "a screen goes `on screen`, `on world` or `on panel`");
    }
  }
  if (accept_word("size")) {
    if (cur().kind != Tok::Int) unexpected("the screen's width in layer units");
    d->size_w = cur().text;
    advance();
    if (!accept_word("by")) fail(Code::MOL0110, cur().span, "size reads `size 400 by 240`");
    if (cur().kind != Tok::Int) unexpected("the screen's height in layer units");
    d->size_h = cur().text;
    advance();
  }
  if (accept_word("when")) d->cond = expression();
  members(*d, Scope::Screen);
  return d;
}

DeclP Parser::vector_decl() {
  DeclP d = make_decl(DK::Vector);
  d->name = expect_ident("a vector name");
  d->span = join(d->span, prev().span);
  if (cur().kind != Tok::Str) unexpected("the vector's file path");
  d->label = cur().text;
  advance();
  expect("=", "a vector names what it holds: `vector v \"path\" = fn_name`");
  d->value = expression();
  return d;
}

void Parser::members(Decl& d, Scope scope) {
  expect("{", "a block opens with {");
  skip_newlines();
  while (!is("}")) {
    if (cur().kind == Tok::End) fail(Code::MOL0118, cur().span, "the file ended inside " + d.name);
    if (d.kind == DK::Face || d.kind == DK::TypeStruct) {
      Trivia trivia;
      open_item(trivia);
      Span start = cur().span;
      Mark mark;
      if (mark_length() > 0 && peek(mark_length()).kind == Tok::Ident && peek(mark_length() + 1).kind == Tok::Punct && peek(mark_length() + 1).text == ":") mark = take_mark();
      DeclP f = make_decl(DK::FaceField);
      f->weight = mark.weight;
      f->need = mark.need;
      f->weight_span = mark.span;
      f->name = expect_ident("a field name");
      f->span = join(f->span, prev().span);
      expect(":", "a field reads `name: type`");
      f->type = type_ref();
      f->extent = join(start, prev().span);
      static_cast<Trivia&>(*f) = std::move(trivia);
      close_item(*f);
      if (accept(",")) {
        skip_newlines();
      } else {
        end_line();
      }
      d.members.push_back(std::move(f));
      continue;
    }
    declarations(scope, d.members);
  }
  take_closing(d.closing);
  advance();
}

size_t Parser::mark_length() const {
  size_t n = 0;
  if (peek(0).kind == Tok::Ident && weight_level(peek(0).text) >= 0) n = 1;
  if (peek(n).kind == Tok::Ident && peek(n).text == "need") n += 1;
  return n;
}

bool Parser::mark_here(bool group_ok) const {
  // What a leading word may stand before. Any other word after it, or a `:` or `=`, means it's a name.
  static const std::set<std::string> starts = {"fn", "var", "let", "kind", "behaviour", "rule", "on", "recipe", "screen", "state", "art", "part", "key", "in",
                                               "draw", "show", "table", "list", "action", "stub", "shader", "type", "const", "space", "spawn"};
  size_t n = mark_length();
  if (n == 0) return false;
  const Token& after = peek(n);
  if (after.kind == Tok::Punct && after.text == "{") return group_ok;
  return after.kind == Tok::Ident && starts.count(after.text) != 0;
}

Parser::Mark Parser::take_mark() {
  Mark m;
  m.span = cur().span;
  if (weight_level(cur().text) >= 0) {
    m.weight = weight_level(cur().text);
    advance();
  }
  if (is_word("need")) {
    m.need = true;
    advance();
  }
  m.span = join(m.span, prev().span);
  return m;
}

void Parser::declarations(Scope scope, std::vector<DeclP>& out) {
  if (!mark_here(true) || peek(mark_length()).kind != Tok::Punct) {
    out.push_back(declaration(scope));
    return;
  }
  // `extra { ... }`: one weight for every piece inside, unless a piece says its own.
  Trivia trivia;
  open_item(trivia);
  Mark mark = take_mark();
  expect("{", "a group opens with {");
  close_item(trivia);
  skip_newlines();
  int id = ++groups_;
  size_t first = out.size();
  while (!is("}")) {
    if (cur().kind == Tok::End) fail(Code::MOL0118, cur().span, "the file ended inside a group");
    if (mark_here(true) && peek(mark_length()).kind == Tok::Punct) fail(Code::MOL0114, cur().span, "a group can't hold another group: give the piece its own word");
    out.push_back(declaration(scope));
  }
  if (out.size() == first) fail(Code::MOL0110, mark.span, "a group holds at least one piece");
  take_closing(out.back()->group_closing);
  advance();
  for (size_t i = first; i < out.size(); i += 1) {
    out[i]->group = id;
    out[i]->group_weight = mark.weight;
    out[i]->group_need = mark.need;
    out[i]->group_span = mark.span;
  }
  out[first]->group_trivia = std::move(trivia);
  end_line();
}

DeclP Parser::declaration(Scope scope) {
  Trivia trivia;
  open_item(trivia);
  reject_unsupported_word();
  Span start = cur().span;
  Mark mark;
  if (mark_here(false)) mark = take_mark();
  if (cur().kind != Tok::Ident) unexpected(scope == Scope::Top ? "a declaration" : "a member");
  std::string word = cur().text;
  DeclP d;
  if (scope == Scope::Top || scope == Scope::Target) {
    bool stub = word == "stub";
    if (stub) {
      advance();
      word = cur().text;
    }
    d = top_keyword(word, stub);
    if (!d) d = member_keyword(word, scope);
    if (d->kind == DK::Require && scope != Scope::Target) fail(Code::MOL0521, d->span, "`require` sits inside a target section: `target all { require " + d->name + " }`");
    if (scope == Scope::Target && d->kind != DK::Fn) {
      if (d->kind == DK::Module || d->kind == DK::Use || d->kind == DK::Target) {
        fail(Code::MOL0114, d->span, "`" + word + "` can't sit inside a target");
      }
    }
  } else if ((scope == Scope::Kind || scope == Scope::State) && override_here()) {
    d = override_decl();
  } else {
    d = member_keyword(word, scope);
  }
  d->extent = join(start, prev().span);
  if (mark.span.line != 0 && (mark.weight >= 0 || mark.need)) {
    if (!weighs(d->kind)) fail(Code::MOL0114, mark.span, "a weight word goes on a field, var, let, fn, kind, rule, on, recipe, screen, state, art line, part, draw or show");
    d->weight = mark.weight;
    d->need = mark.need;
    d->weight_span = mark.span;
  }
  static_cast<Trivia&>(*d) = std::move(trivia);
  close_item(*d);
  end_line();
  return d;
}

DeclP Parser::top_keyword(const std::string& word, bool stub) {
  if (stub && word != "fn" && word != "type" && word != "const" && word != kModuleWord) {
    fail(Code::MOL0110, cur().span, std::string("stub declares a fn, type, const or ") + kModuleWord);
  }
  if (word == kModuleWord) {
    advance();
    DeclP d = make_decl(stub ? DK::StubModule : DK::Module);
    d->stub = stub;
    d->name = dotted_name("a module name");
    d->span = join(d->span, prev().span);
    return d;
  }
  if (word == "from") fail(Code::MOL0601, cur().span, "`from` is reserved for starting from a recipe, and it isn't lowered yet");
  if (word == "use") {
    advance();
    DeclP d = make_decl(DK::Use);
    d->name = dotted_name("a module path");
    d->span = join(d->span, prev().span);
    if (is_word("as")) fail(Code::MOL0111, cur().span, "no import aliases: a name means one thing everywhere");
    return d;
  }
  if (word == "const") { advance(); return const_decl(stub); }
  if (word == "type") { advance(); return type_decl(stub); }
  if (word == "fn") { advance(); return fn_decl(stub); }
  if (word == "shader" && !stub) { advance(); return fn_decl(false, true); }
  if (word == "event") { advance(); return event_decl(); }
  if (word == "face") { advance(); return face_decl(); }
  if (word == "recipe") { advance(); return block_decl(DK::Recipe, Scope::Recipe); }
  if (word == "show") {
    advance();
    DeclP d = make_decl(DK::Entry);
    d->value = postfix();
    if (accept_word("where")) {
      d->bind = expect_ident("a value's name after where");
      expect("=", "where reads `where kind = pulse`");
      d->target = postfix();
    }
    d->span = join(d->span, prev().span);
    return d;
  }
  if (word == "anim") {
    advance();
    DeclP d = make_decl(DK::Anim);
    d->name = expect_ident("an animation name");
    if (!accept_word("on")) fail(Code::MOL0110, cur().span, "an animation reads `anim name on thing { frames: 16, view: eight }`");
    d->label = expect_ident("what it animates");
    d->span = join(d->span, prev().span);
    field_inits(d->fields);
    return d;
  }
  if (word == "cameras" && !stub && next_token().kind == Tok::Ident) {
    // `cameras follow, orbit`: the camera kinds this game can use (M16), as molten.json's "cameras" says them.
    advance();
    DeclP d = make_decl(DK::Cameras);
    d->names.push_back(expect_ident("a camera kind"));
    while (accept(",")) d->names.push_back(expect_ident("a camera kind"));
    d->span = join(d->span, prev().span);
    return d;
  }
  if (word == "camera" && !stub && next_token().kind == Tok::Ident) {
    // `camera NAME KIND [on TARGET] [when COND] [blend N [EASE] | cut] [read] { FIELD: VALUE }`: one camera (M16).
    advance();
    DeclP d = make_decl(DK::Camera);
    d->name = expect_ident("a camera's name");
    d->label = expect_ident("a camera kind: follow, orbit, first_person, third_person, top_down, side_scroller, iso, rts, rail or cinematic");
    if (accept_word("on")) d->target = postfix();
    if (accept_word("when")) d->cond = expression();
    if (accept_word("blend")) {
      d->every = postfix();
      if (cur().kind == Tok::Ident && !is_word("read")) d->bind = expect_ident("an ease: linear, ease_in, ease_out or smooth");
    } else if (accept_word("cut")) {
      d->rank = "cut";
    }
    d->back = accept_word("read");
    d->span = join(d->span, prev().span);
    if (is("{")) field_inits(d->fields);
    return d;
  }
  if (word == "behaviour") {
    advance();
    DeclP d = block_decl(DK::Kind, Scope::Kind);
    d->behaviour = true;
    return d;
  }
  if (word == "kind") { advance(); return block_decl(DK::Kind, Scope::Kind); }
  if (word == "space") { advance(); return block_decl(DK::Space, Scope::Space); }
  if (word == "state") { advance(); return block_decl(DK::State, Scope::State); }
  if (word == "screen") { advance(); return screen_decl(); }
  if (word == "theme" && next_token().kind == Tok::Punct && next_token().text == "{") {
    // The game's one theme (M17): `theme { accent = 0xffb347  radius = 8 }`. Each line is a style.
    DeclP d = make_decl(DK::Theme);
    advance();
    d->name = "theme";
    members(*d, Scope::Theme);
    return d;
  }
  if (word == "vector") { advance(); return vector_decl(); }
  if (word == "target") {
    advance();
    if (!is_word("where")) return block_decl(DK::Target, Scope::Target);
    // `target where FILTER {`: the filter is kept as written, words that touch kept together, so `gpu-fixed` stays one.
    DeclP d = make_decl(DK::Target);
    advance();
    d->name = "where";
    const Token* last = nullptr;
    while (!is("{") && cur().kind != Tok::End && cur().kind != Tok::Newline) {
      bool touches = last != nullptr && last->span.line == cur().span.line && last->span.end_col == cur().span.col;
      if (last != nullptr && !touches) d->filter += " ";
      d->filter += cur().text;
      last = &cur();
      advance();
    }
    if (d->filter.empty()) fail(Code::MOL0520, d->span, "a filter follows `where`: `target where bits <= 8 {`");
    d->span = join(d->span, prev().span);
    members(*d, Scope::Target);
    return d;
  }
  if (word == "level" && !stub && next_token().kind == Tok::Str) {
    // `level "arena.level.json"`: the map the game starts on. A recipe's `level NAME = value` is a member, so never here.
    DeclP d = make_decl(DK::LevelFile);
    advance();
    d->label = cur().text;
    advance();
    d->span = join(d->span, prev().span);
    return d;
  }
  if (word == "require") {
    DeclP d = make_decl(DK::Require);
    advance();
    d->name = dotted_name("a name the game declares");
    d->span = join(d->span, prev().span);
    return d;
  }
  if (word == "fix") {
    advance();
    DeclP d = make_decl(DK::Fix);
    d->value = postfix();
    if (accept("=")) d->target = expression();
    while (cur().kind == Tok::Ident) {
      FieldInit option;
      option.span = cur().span;
      option.name = expect_ident("an option");
      expect(":", "an option reads `size: 16`");
      option.value = postfix();
      d->fields.push_back(std::move(option));
    }
    d->span = join(d->span, prev().span);
    return d;
  }
  if (word == "always") {
    advance();
    DeclP d = make_decl(DK::Always);
    d->value = expression();
    d->span = d->value->span;
    return d;
  }
  return nullptr;
}

std::unique_ptr<Module> Parser::module() {
  auto m = std::make_unique<Module>();
  m->file = file_;
  try {
    skip_newlines();
    bool first = true;
    while (cur().kind != Tok::End) {
      std::vector<DeclP> got;
      declarations(Scope::Top, got);
      for (DeclP& d : got) {
      if (first && d->kind != DK::Module) fail(Code::MOL0113, d->span, "the first declaration has to be `module name`");
      if (!first && d->kind == DK::Module) fail(Code::MOL0113, d->span, "a file has one module line");
      if (first) {
        m->name = d->name;
        size_t dot = d->name.rfind('.');
        m->short_name = dot == std::string::npos ? d->name : d->name.substr(dot + 1);
      }
      first = false;
      m->decls.push_back(std::move(d));
      }
    }
    if (first) fail(Code::MOL0113, cur().span, "the first declaration has to be `module name`");
    take_closing(m->closing);
  } catch (const ParseStop&) {
    return nullptr;
  }
  return m;
}

std::unique_ptr<Module> parse_module(const std::string& text, int file, Diagnostics& diags) {
  Lexed lexed = lex(text, file, diags);
  if (lexed.failed) return nullptr;
  Parser parser(std::move(lexed), file, diags);
  return parser.module();
}

}  // namespace molten
