// Members of kind, recipe, space, state, screen and table blocks.
#include "parser_impl.hpp"

namespace molten {

namespace {

// Which blocks allow a member.
bool allowed(const std::string& word, Scope scope) {
  auto in = [&](std::initializer_list<const char*> words) {
    for (const char* w : words) {
      if (word == w) return true;
    }
    return false;
  };
  switch (scope) {
    case Scope::Top:
    case Scope::Target:
      return false;
    case Scope::Kind:
      return in({"key", "tier", "in", "art", "var", "let", "always", "join", "rule", "on", "draw", "show", "home", "spawn", "wear", "keep"});
    case Scope::Recipe:
      return in({"identity", "level", "part"});
    case Scope::Space:
      return in({"cells", "keep", "item", "level"});
    case Scope::State:
      return in({"var", "let", "on", "action", "pause", "rule"});
    case Scope::Screen:
      return in({"tier", "var", "let", "title", "note", "tabs", "table", "list", "alert", "button", "action", "text", "style", "on", "bar", "panel",
                 "scroll", "menu", "popup", "dialog", "hud", "inventory", "slot", "chat", "subtitle", "tooltip"});
    case Scope::Widget:
      return in({"title", "note", "table", "list", "alert", "button", "text", "style", "on", "bar", "panel", "scroll", "menu", "popup", "dialog",
                 "hud", "inventory", "slot", "chat", "subtitle", "tooltip"});
    case Scope::Theme:
      return true;
    case Scope::Table:
      return in({"each", "column", "button", "text"});
  }
  return false;
}

bool known_member(const std::string& word) {
  static const char* const words[] = {"key",   "tier",  "in",    "art",  "var",    "let",  "always", "join",  "rule", "on",     "draw",  "show",  "home",
                                      "spawn", "identity", "level", "part", "cells", "keep", "item", "action", "pause", "title", "note", "tabs",  "table", "list",
                                      "alert", "button", "text", "each", "column", "wear", "style", "bar", "panel", "scroll", "menu",
                                      "popup", "dialog", "hud", "inventory", "slot", "chat", "subtitle", "tooltip"};
  for (const char* w : words) {
    if (word == w) return true;
  }
  return false;
}

}  // namespace

DeclP Parser::named_value(DK kind) {
  DeclP d = make_decl(kind);
  d->name = expect_ident("a name");
  d->span = join(d->span, prev().span);
  expect("=", "this member reads `name = value`");
  d->value = expression();
  return d;
}

// An override in a block with a `from`: a name, then =, +=, *= or in. No member word is ever followed by one of those.
bool Parser::override_here() const {
  if (cur().kind != Tok::Ident) return false;
  const Token& next = next_token();
  if (next.kind == Tok::Ident) return next.text == "in";
  return next.kind == Tok::Punct && (next.text == "=" || next.text == "+=" || next.text == "*=" || next.text == "-=" || next.text == "/=");
}

DeclP Parser::override_decl() {
  DeclP d = make_decl(DK::Override);
  d->name = expect_ident("a field name");
  d->span = join(d->span, prev().span);
  if (accept_word("in")) {
    d->how = "in";
    d->value = binary_level(kCompareLevel + 1);
    expect("..", "a clamp reads `hp in 10..60`");
    d->else_value = binary_level(kCompareLevel + 1);
    return d;
  }
  if (!is("=") && !is("+=") && !is("*=")) fail(Code::MOL0110, cur().span, "an override sets, adds, multiplies or clamps: `hp = 45`, `hp += 5`, `hp *= 2` or `hp in 10..60`");
  d->how = cur().text;
  advance();
  d->value = expression();
  return d;
}

DeclP Parser::rule_decl() {
  DeclP d = make_decl(DK::Rule);
  d->name = expect_ident("a rule name");
  d->span = join(d->span, prev().span);
  d->paused = accept_word("paused");
  if (accept_word("every")) d->every = expression();
  if (accept_word("when")) d->cond = expression();
  block(d->body);
  return d;
}

DeclP Parser::on_decl() {
  DeclP d = make_decl(DK::On);
  d->name = expect_ident("an event name");
  d->span = join(d->span, prev().span);
  // A region event: `on enter(region "gate")`, `on leave(region "gate")`.
  if ((d->name == "enter" || d->name == "leave") && is("(") && next_token().kind == Tok::Ident && next_token().text == "region") {
    advance();
    advance();
    if (cur().kind != Tok::Str) unexpected("the region's name, as `region \"gate\"`");
    d->region = cur().text;
    advance();
    expect(")", "a region event reads `on enter(region \"gate\")`");
    d->has_params = true;
  } else {
    params(*d, false);
  }
  // A trigger's words, in this order: its name, its folder, off, and its condition.
  if (accept_word("trigger")) {
    if (cur().kind != Tok::Str) unexpected("the trigger's name, as `trigger \"Open gate\"`");
    d->trigger_name = cur().text;
    advance();
  }
  if (accept_word("folder")) {
    if (cur().kind != Tok::Str) unexpected("the trigger's folder, as `folder \"Doors\"`");
    d->trigger_folder = cur().text;
    advance();
  }
  d->trigger_off = accept_word("off");
  if (accept_word("when")) d->cond = expression();
  block(d->body);
  return d;
}

void Parser::clauses(Decl& d) {
  int last = 0;
  auto order = [&](int step) {
    if (step <= last) fail(Code::MOL0117, cur().span, "clauses go in the order at, when, tier, rank, else");
    last = step;
  };
  while (true) {
    if (is_word("at")) {
      order(1);
      advance();
      d.at = expression();
    } else if (is_word("when")) {
      order(2);
      advance();
      d.cond = expression();
    } else if (is_word("tier")) {
      order(3);
      advance();
      d.tier_span = cur().span;
      d.tier = expect_ident("a tier");
    } else if (is_word("rank")) {
      order(4);
      advance();
      if (cur().kind != Tok::Int) unexpected("a rank number");
      d.rank = cur().text;
      advance();
    } else if (is_word("else")) {
      order(5);
      advance();
      d.else_value = expression();
    } else {
      return;
    }
  }
}

DeclP Parser::draw_decl(DK kind) {
  DeclP d = make_decl(kind);
  if (kind == DK::Draw && is_word("space") && next_token().kind == Tok::Ident) {
    advance();
    d->draw_space = true;
  }
  d->value = postfix();
  d->span = d->value->span;
  clauses(*d);
  return d;
}

DeclP Parser::home_decl() {
  DeclP d = make_decl(DK::Home);
  d->name = expect_ident("a home name");
  d->span = join(d->span, prev().span);
  params(*d, false);
  expect("=", "home reads `home name(f) = value`");
  d->value = expression();
  return d;
}

DeclP Parser::spawn_decl() {
  DeclP d = make_decl(DK::SpawnEach);
  d->name = expect_ident("the kind to spawn");
  d->span = join(d->span, prev().span);
  if (!accept_word("each")) fail(Code::MOL0110, cur().span, "a member spawn reads `spawn Kind each list { ... }`");
  d->value = expression();
  field_inits(d->fields);
  return d;
}

DeclP Parser::action_decl() {
  DeclP d = make_decl(DK::Action);
  d->name = expect_ident("an action name");
  d->span = join(d->span, prev().span);
  if (is("(")) params(*d, true);
  block(d->body);
  return d;
}

DeclP Parser::table_decl(DK kind) {
  DeclP d = make_decl(kind);
  if (is_word("none")) {
    d->name = "none";
    d->cut_none = true;
    advance();
    return d;
  }
  d->name = expect_ident("a name");
  d->span = join(d->span, prev().span);
  clauses(*d);
  members(*d, Scope::Table);
  return d;
}

DeclP Parser::button_decl() {
  DeclP d = make_decl(DK::Button);
  if (cur().kind != Tok::Str) unexpected("the button's label");
  d->label = cur().text;
  advance();
  expect("=", "a button reads `button \"Label\" = action`");
  ExprP first = expression();
  if (accept("=")) {
    d->target = std::move(first);
    d->value = expression();
  } else {
    d->value = std::move(first);
  }
  if (accept_word("off")) d->off = expression();
  if (accept_word("back")) d->back = true;
  return d;
}

// A widget of the UI layer (M17), in a screen or another widget.
DeclP Parser::widget_decl(const std::string& word) {
  DeclP d = make_decl(DK::Widget);
  d->name = word;
  if (word == "bar") {
    // `bar "Hull" = hull of 100`
    if (cur().kind != Tok::Str) unexpected("the bar's label");
    d->label = cur().text;
    advance();
    expect("=", "a bar reads `bar \"Hull\" = value of most`");
    d->value = expression();
    if (!accept_word("of")) fail(Code::MOL0110, cur().span, "a bar says what's full: `bar \"Hull\" = hull of 100`");
    d->target = expression();
    return d;
  }
  if (word == "slot") {
    // A slot reads as a button does: `slot "Key" = game.use(0)`.
    DeclP b = button_decl();
    b->kind = DK::Widget;
    b->name = "slot";
    return b;
  }
  if (word == "subtitle" || word == "tooltip") {
    d->value = expression();
    return d;
  }
  if (word == "chat") {
    d->value = expression();
    if (accept_word("rows")) {
      if (cur().kind != Tok::Int) unexpected("how many rows the chat shows");
      d->count = cur().text;
      advance();
    }
    return d;
  }
  // A block: `menu`, `panel`, `hud`, `popup NAME`, `dialog NAME`, `scroll rows N`, `inventory cols N`, each `when C`.
  if (cur().kind == Tok::Ident && cur().text != "when" && cur().text != "rows" && cur().text != "cols") {
    d->bind = expect_ident("the widget's name");
    d->span = join(d->span, prev().span);
  } else if (word == "popup" || word == "dialog") {
    unexpected("the " + word + "'s name, as `" + word + " confirm {`");
  }
  if ((word == "scroll" && accept_word("rows")) || (word == "inventory" && accept_word("cols"))) {
    if (cur().kind != Tok::Int) unexpected(word == "scroll" ? "how many rows show" : "how many columns");
    d->count = cur().text;
    advance();
  }
  if (accept_word("when")) d->cond = expression();
  members(*d, Scope::Widget);
  return d;
}

DeclP Parser::keep_decl() {
  DeclP d = make_decl(DK::Keep);
  while (true) {
    KeepLimit limit;
    limit.span = cur().span;
    limit.target = expect_ident("a target name");
    if (cur().kind != Tok::Int) unexpected("how many to keep");
    limit.count = cur().text;
    advance();
    d->keeps.push_back(std::move(limit));
    if (!accept(",")) break;
  }
  return d;
}

DeclP Parser::member_keyword(const std::string& word, Scope scope) {
  if (scope == Scope::Theme) {
    // A theme's line is a style without the word: `accent = 0xffb347`.
    DeclP d = make_decl(DK::Style);
    d->ui_on = "theme";
    d->name = expect_ident("a style name");
    d->span = join(d->span, prev().span);
    expect("=", "a theme line reads `name = value`");
    d->value = expression();
    return d;
  }
  if (!allowed(word, scope)) {
    if (known_member(word)) fail(Code::MOL0114, cur().span, "`" + word + "` isn't allowed here");
    fail(Code::MOL0111, cur().span, "`" + word + "` doesn't start a declaration or member");
  }
  advance();
  if (word == "key" || word == "in") {
    DeclP d = make_decl(word == "key" ? DK::Key : DK::In);
    d->name = expect_ident("a field name");
    d->span = join(d->span, prev().span);
    expect(":", "this field reads `name: type`");
    d->type = type_ref();
    return d;
  }
  if (word == "tier") {
    DeclP d = make_decl(DK::Tier);
    d->tier_span = cur().span;
    d->tier = expect_ident("a tier");
    return d;
  }
  if (word == "art") return named_value(DK::Art);
  if (word == "let") return named_value(DK::Let);
  if (word == "item") {
    DeclP d = make_decl(DK::Item);
    d->name = expect_ident("an item name");
    d->span = join(d->span, prev().span);
    params(*d, false);
    expect("=", "item reads `item name(cell) = value`");
    d->value = expression();
    return d;
  }
  if (word == "level") return named_value(DK::Level);
  if (word == "part") {
    DeclP d = make_decl(DK::Part);
    d->span = cur().span;
    d->name = dotted_name("a part path");
    if (accept("[")) {
      if (!accept_word("each")) fail(Code::MOL0110, cur().span, "a part's list reads `part gun[each list] = value`");
      d->key = expression();
      expect("]", "a part's list closes with ]");
    }
    d->span = join(d->span, prev().span);
    expect("=", "a part reads `part path = value`");
    if (is_word("from")) fail(Code::MOL0601, cur().span, "`from` is reserved for swapping a part in, and it isn't lowered yet");
    if (is_word("file") && next_token().kind == Tok::Str) {
      advance();
      d->label = cur().text;
      advance();
    } else {
      d->value = expression();
    }
    while (accept_word("tag")) d->names.push_back(expect_ident("a tag"));
    if (is("{")) field_inits(d->fields);
    if (accept_word("on")) d->target = postfix();
    return d;
  }
  if (word == "identity") {
    DeclP d = make_decl(DK::Identity);
    expect("=", "identity reads `identity = value`");
    d->value = expression();
    return d;
  }
  if (word == "var") {
    DeclP d = make_decl(DK::Var);
    d->name = expect_ident("a field name");
    d->span = join(d->span, prev().span);
    expect(":", "a var declares its type: `var name: type = value`");
    d->type = type_ref();
    expect("=", "a var has a start value");
    d->value = expression();
    if (accept_word("save")) {
      if (cur().kind != Tok::Str) unexpected("a save name");
      d->save = cur().text;
      advance();
    }
    return d;
  }
  if (word == "always") {
    DeclP d = make_decl(DK::Always);
    d->value = expression();
    d->span = d->value->span;
    return d;
  }
  if (word == "wear") {
    DeclP d = make_decl(DK::Wear);
    d->name = expect_ident("the art this wears");
    d->span = join(d->span, prev().span);
    expect(":", "wear reads `wear art: var = value`");
    d->bind = expect_ident("the var that holds the wear");
    expect("=", "wear reads `wear art: var = value`");
    d->value = expression();
    return d;
  }
  if (word == "join") {
    DeclP d = make_decl(DK::Join);
    d->name = expect_ident("a face name");
    d->span = join(d->span, prev().span);
    field_inits(d->fields);
    return d;
  }
  if (word == "rule") return rule_decl();
  if (word == "on" && (scope == Scope::Screen || scope == Scope::Widget)) {
    // `on back = game.close()`: what an input does here, over the widget's own behaviour.
    DeclP d = make_decl(DK::UiOn);
    d->name = expect_ident("an input: up, down, left, right, confirm or back");
    d->span = join(d->span, prev().span);
    expect("=", "an input reads `on back = game.close()`");
    d->value = expression();
    return d;
  }
  if (word == "style") return named_value(DK::Style);
  if (word == "bar" || word == "panel" || word == "scroll" || word == "menu" || word == "popup" || word == "dialog" || word == "hud" || word == "inventory" ||
      word == "slot" || word == "chat" || word == "subtitle" || word == "tooltip")
    return widget_decl(word);
  if (word == "on") return on_decl();
  if (word == "draw") return draw_decl(DK::Draw);
  if (word == "show") return draw_decl(DK::Show);
  if (word == "home") return home_decl();
  if (word == "spawn") return spawn_decl();
  if (word == "action") return action_decl();
  if (word == "pause") {
    DeclP d = make_decl(DK::Pause);
    if (!accept_word("when")) fail(Code::MOL0110, cur().span, "pause reads `pause when condition`");
    d->cond = expression();
    return d;
  }
  if (word == "table") return table_decl(DK::Table);
  if (word == "list") return table_decl(DK::List);
  if (word == "button") return button_decl();
  if (word == "keep") return keep_decl();
  if (word == "tabs") {
    DeclP d = make_decl(DK::Tabs);
    d->name = expect_ident("the var the tabs set");
    d->span = join(d->span, prev().span);
    expect("{", "tabs list their members in { }");
    while (!is("}")) {
      Tab tab;
      tab.name = expect_ident("a tab name");
      if (cur().kind != Tok::Str) unexpected("the tab's label");
      tab.label = cur().text;
      advance();
      d->tabs.push_back(std::move(tab));
      if (!accept(",")) break;
    }
    expect("}", "tabs close with }");
    return d;
  }
  if (word == "each") {
    DeclP d = make_decl(DK::Each);
    d->bind = expect_ident("a name after each");
    d->span = join(d->span, prev().span);
    if (!accept_word("in")) fail(Code::MOL0110, cur().span, "each reads `each x in list key x.id`");
    d->value = expression();
    if (!accept_word("key")) fail(Code::MOL0110, cur().span, "each needs a key, so rows stay put when the list changes");
    d->key = expression();
    return d;
  }
  if (word == "column") {
    DeclP d = make_decl(DK::Column);
    if (cur().kind != Tok::Str) unexpected("the column's title");
    d->label = cur().text;
    advance();
    expect("=", "a column reads `column \"Title\" = value`");
    d->value = expression();
    return d;
  }
  if (word == "cells") {
    DeclP d = make_decl(DK::Cells);
    d->value = expression();
    return d;
  }
  // title, note, alert and text each hold one expression.
  DK kind = word == "title" ? DK::Title : word == "note" ? DK::Note : word == "alert" ? DK::Alert : DK::Text;
  DeclP d = make_decl(kind);
  d->value = expression();
  return d;
}

}  // namespace molten
