#include "format.hpp"

#include "weights.hpp"

namespace molten {

namespace {

// Set while `fmt` writes a file: a line's leading word is written as the word. Otherwise (what `outline` shows, and the
// ids and comments a lowering writes) a draw's or show's own level reads as its old tier clause, so a game builds the
// same whichever way its levels are spelled.
bool g_writing = false;
// A piece's path names it, not its level: `Ship: draw spot(x, 1, 1)` whichever way the line says how true it stays.
bool g_path = false;

// The leading words of a piece, as written: its level, then `need`.
std::string mark_text(int weight, bool need) { return std::string(weight >= 0 ? std::string(weight_word(weight)) + " " : "") + (need ? "need " : ""); }

std::string pad(int depth) { return std::string(static_cast<size_t>(depth) * 2, ' '); }

std::string join_exprs(const std::vector<ExprP>& kids, const std::vector<std::string>& names, const std::vector<bool>& written, size_t from) {
  std::string out;
  for (size_t i = from; i < kids.size(); i += 1) {
    if (i > from) out += ", ";
    const std::string& name = names[i - from];
    if (!name.empty()) out += name + ": ";
    if (written[i - from]) out += "mut ";
    out += format_expr(*kids[i]);
  }
  return out;
}

std::string field_list(const std::vector<FieldInit>& fields) {
  if (fields.empty()) return "{ }";
  std::string out = "{ ";
  for (size_t i = 0; i < fields.size(); i += 1) {
    if (i > 0) out += ", ";
    out += fields[i].name;
    if (fields[i].value) out += ": " + format_expr(*fields[i].value);
  }
  return out + " }";
}

std::string param_list(const std::vector<Param>& params) {
  std::string out;
  for (size_t i = 0; i < params.size(); i += 1) {
    if (i > 0) out += ", ";
    out += (params[i].is_mut ? "mut " : "") + params[i].name;
    if (params[i].type) out += ": " + format_type(*params[i].type);
    if (params[i].low) out += " in " + format_expr(*params[i].low) + ".." + format_expr(*params[i].high);
    if (params[i].fallback) out += " = " + format_expr(*params[i].fallback);
  }
  return out;
}

// ` from BASE`, as fmt writes it. Elsewhere a derived block reads as the plain one it expands to: the comments and ids a
// lowering writes are the same bytes as for the block written out by hand, and a piece's path doesn't move with its base.
std::string from_text(const Decl& d) { return d.base.empty() || !g_writing ? "" : " from " + d.base; }

std::string clause_text(const Decl& d) {
  std::string out;
  if (d.at) out += " at " + format_expr(*d.at);
  if (d.cond) out += " when " + format_expr(*d.cond);
  // The old clause only where the source still says it; a leading word is the writer's, before the line.
  if (!d.tier.empty() && !g_path) out += " tier " + d.tier;
  if (!d.rank.empty()) out += " rank " + d.rank;
  if (d.else_value) out += " else " + format_expr(*d.else_value);
  return out;
}

class Writer {
 public:
  void comments(const std::vector<Comment>& list, int depth, bool first) {
    for (size_t i = 0; i < list.size(); i += 1) {
      if (list[i].blank_before && !(first && i == 0)) out_ += "\n";
      out_ += pad(depth) + list[i].text + "\n";
    }
  }

  void open(const Trivia& t, int depth, bool first) {
    if (t.leading.empty()) {
      if (t.blank_before && !first) out_ += "\n";
    } else {
      comments(t.leading, depth, first);
      if (t.blank_after_comments) out_ += "\n";
    }
  }

  void line(const Trivia& t, int depth, const std::string& text) {
    out_ += pad(depth) + text;
    tail(t);
  }

  void tail(const Trivia& t) {
    if (!t.trailing.empty()) out_ += " " + t.trailing;
    out_ += "\n";
  }

  void raw(const std::string& text) { out_ += text; }

  void block(const Block& b, int depth) {
    bool first = true;
    for (const StmtP& s : b.stmts) {
      stmt(*s, depth, first);
      first = false;
    }
    comments(b.closing, depth, first);
  }

  void if_chain(const Stmt& s, int depth) {
    raw("if " + format_expr(*s.a) + " {\n");
    block(s.then_block, depth + 1);
    raw(pad(depth) + "}");
    if (!s.has_else) return;
    raw(" else ");
    if (s.else_is_if) {
      if_chain(*s.else_block.stmts[0], depth);
      return;
    }
    raw("{\n");
    block(s.else_block, depth + 1);
    raw(pad(depth) + "}");
  }

  void stmt(const Stmt& s, int depth, bool first) {
    open(s, depth, first);
    switch (s.kind) {
      case SK::Let:
        line(s, depth, "let " + s.name + " = " + format_expr(*s.a));
        break;
      case SK::Return:
        line(s, depth, "return " + format_expr(*s.a));
        break;
      case SK::Assign:
        line(s, depth, format_expr(*s.a) + " = " + format_expr(*s.b));
        break;
      case SK::Send:
        line(s, depth, "send " + format_expr(*s.a) + " " + s.name + " " + field_list(s.fields));
        break;
      case SK::Spawn:
        line(s, depth, "spawn " + s.name + " " + field_list(s.fields));
        break;
      case SK::Lose:
        line(s, depth, "lose " + format_expr(*s.a));
        break;
      case SK::End:
        line(s, depth, "end");
        break;
      case SK::For:
        raw(pad(depth) + "for " + s.name + " in " + format_expr(*s.a) + " {\n");
        block(s.then_block, depth + 1);
        raw(pad(depth) + "}");
        tail(s);
        break;
      case SK::If:
        raw(pad(depth));
        if_chain(s, depth);
        tail(s);
        break;
    }
  }

  void braces(const Decl& d, int depth) {
    raw(pad(depth) + mark_ + format_header(d) + " {\n");
    bool first = decls(d.expanded ? d.written : d.members, depth + 1);
    comments(d.closing, depth + 1, first);
    raw(pad(depth) + "}");
    tail(d);
  }

  // A list of declarations, with each `extra { ... }` group written back around its members. True if it wrote none.
  bool decls(const std::vector<DeclP>& list, int depth) {
    bool first = true;
    for (size_t i = 0; i < list.size(); i += 1) {
      const Decl& d = *list[i];
      if (d.group == 0) {
        decl(d, depth, first);
        first = false;
        continue;
      }
      const Trivia& t = d.group_trivia;
      open(t, depth, first);
      out_ += pad(depth) + mark_text(d.group_weight, d.group_need) + "{";
      tail(t);
      size_t end = i;
      while (end + 1 < list.size() && list[end + 1]->group == d.group) end += 1;
      for (size_t k = i; k <= end; k += 1) decl(*list[k], depth + 1, k == i);
      comments(list[end]->group_closing, depth + 1, false);
      out_ += pad(depth) + "}\n";
      first = false;
      i = end;
    }
    return first;
  }

  void body(const Decl& d, int depth) {
    raw(pad(depth) + mark_ + format_header(d) + " {\n");
    block(d.body, depth + 1);
    raw(pad(depth) + "}");
    tail(d);
  }

  void decl(const Decl& d, int depth, bool first) {
    open(d, depth, first);
    mark_ = mark_text(d.weight, d.need);
    switch (d.kind) {
      case DK::Fn:
        if (d.stub) {
          line(d, depth, format_header(d));
        } else {
          body(d, depth);
        }
        break;
      case DK::Rule:
      case DK::On:
      case DK::Action:
        body(d, depth);
        break;
      case DK::Face:
      case DK::Recipe:
      case DK::Kind:
      case DK::Space:
      case DK::State:
      case DK::Screen:
      case DK::Target:
      case DK::Theme:
        braces(d, depth);
        break;
      case DK::Widget:
        if (d.name == "bar" || d.name == "slot" || d.name == "subtitle" || d.name == "tooltip" || d.name == "chat") {
          line(d, depth, format_header(d));
        } else {
          braces(d, depth);
        }
        break;
      case DK::TypeStruct:
        if (d.members.empty() && d.stub) {
          line(d, depth, format_header(d));
        } else {
          braces(d, depth);
        }
        break;
      case DK::Table:
      case DK::List:
        if (d.cut_none) {
          line(d, depth, format_header(d));
        } else {
          braces(d, depth);
        }
        break;
      default:
        line(d, depth, format_header(d));
    }
  }

  std::string take() { return std::move(out_); }

  void line(const Decl& d, int depth, const std::string& text) {
    out_ += pad(depth) + mark_ + text;
    tail(d);
  }

 private:
  std::string out_;
  std::string mark_;
};

}  // namespace

std::string format_type(const TypeRef& t) {
  std::string out;
  if (t.elem) {
    out = "[" + format_type(*t.elem);
    if (!t.size.empty()) out += "; " + t.size;
    out += "]";
  } else {
    out = t.name;
    if (t.low) {
      out += " in " + format_expr(*t.low) + "..";
      if (t.high) out += format_expr(*t.high);
      if (t.step) {
        std::string step = format_expr(*t.step);
        for (size_t at; (at = step.find(" / ")) != std::string::npos;) step.replace(at, 3, "/");
        for (size_t at; (at = step.find(" ^ ")) != std::string::npos;) step.replace(at, 3, "^");
        out += " step " + step;
      }
      if (!t.write.empty()) out += " " + t.write;
      if (t.exact) out += " exact";
    }
  }
  return t.optional ? out + "?" : out;
}

std::string format_expr(const Expr& e) {
  switch (e.kind) {
    case EK::Int:
    case EK::Float:
    case EK::Str:
    case EK::Bool:
    case EK::None:
    case EK::Self:
    case EK::Name:
      return e.text;
    case EK::Field:
      return format_expr(*e.kids[0]) + "." + e.text;
    case EK::Index:
      return format_expr(*e.kids[0]) + "[" + format_expr(*e.kids[1]) + "]";
    case EK::Call:
      return format_expr(*e.kids[0]) + "(" + join_exprs(e.kids, e.arg_names, e.arg_mut, 1) + (e.word.empty() ? "" : ", " + e.word) + ")";
    case EK::Unary:
      return e.text + format_expr(*e.kids[0]);
    case EK::Binary:
      return format_expr(*e.kids[0]) + " " + e.text + " " + format_expr(*e.kids[1]);
    case EK::If: {
      std::string out = "if " + format_expr(*e.kids[0]) + " { " + format_expr(*e.kids[1]) + " } else ";
      if (e.kids[2]->kind == EK::If) return out + format_expr(*e.kids[2]);
      return out + "{ " + format_expr(*e.kids[2]) + " }";
    }
    case EK::Paren:
      return "(" + format_expr(*e.kids[0]) + ")";
    case EK::Fold:
      if (e.text == "fold") return "fold(" + e.bind + " in " + format_expr(*e.kids[0]) + ".." + format_expr(*e.kids[1]) + ", " + e.acc + " = " + format_expr(*e.kids[3]) + ", " + format_expr(*e.kids[2]) + ")";
      return e.text + "(" + e.bind + " in " + format_expr(*e.kids[0]) + ".." + format_expr(*e.kids[1]) + ", " + format_expr(*e.kids[2]) + ")";
    case EK::InRange:
      return format_expr(*e.kids[0]) + " in " + format_expr(*e.kids[1]) + ".." + format_expr(*e.kids[2]);
    case EK::Arrow:
      return e.bind + " => " + format_expr(*e.kids[0]);
  }
  return "";
}

std::string piece_header(const Decl& d) {
  g_path = true;
  std::string out = format_header(d);
  g_path = false;
  return out;
}

std::string format_header(const Decl& d) {
  std::string params = "(" + param_list(d.params) + ")";
  switch (d.kind) {
    case DK::Module:
      return "module " + d.name;
    case DK::StubModule:
      return "stub module " + d.name;
    case DK::Use:
      return "use " + d.name;
    case DK::Anim: {
      std::string out = "anim " + d.name + " on " + d.label + " {";
      for (size_t i = 0; i < d.fields.size(); i += 1) out += (i > 0 ? ", " : " ") + d.fields[i].name + ": " + format_expr(*d.fields[i].value);
      return out + " }";
    }
    case DK::Cameras: {
      std::string out = "cameras ";
      for (size_t i = 0; i < d.names.size(); i += 1) out += (i > 0 ? ", " : "") + d.names[i];
      return out;
    }
    case DK::Camera: {
      std::string out = "camera " + d.name + " " + d.label;
      if (d.target) out += " on " + format_expr(*d.target);
      if (d.cond) out += " when " + format_expr(*d.cond);
      if (d.every) out += " blend " + format_expr(*d.every) + (d.bind.empty() ? "" : " " + d.bind);
      if (d.rank == "cut") out += " cut";
      if (d.back) out += " read";
      if (d.fields.empty()) return out;
      out += " {";
      for (size_t i = 0; i < d.fields.size(); i += 1) out += (i > 0 ? ", " : " ") + d.fields[i].name + (d.fields[i].value ? ": " + format_expr(*d.fields[i].value) : "");
      return out + " }";
    }
    case DK::Const:
      return std::string(d.stub ? "stub " : "") + "const " + d.name + ": " + format_type(*d.type) + (d.value ? " = " + format_expr(*d.value) : "");
    case DK::TypeStruct:
      return std::string(d.stub ? "stub " : "") + "type " + d.name;
    case DK::TypeEnum: {
      std::string out = std::string(d.stub ? "stub " : "") + "type " + d.name + " = ";
      for (size_t i = 0; i < d.names.size(); i += 1) out += (i > 0 ? " | " : "") + d.names[i];
      return out;
    }
    case DK::Fn:
      if (d.shader) return "shader " + d.name + params + " -> " + format_type(*d.ret) + (d.level != 1 ? " level " + std::to_string(d.level) : "");
      return std::string(d.stub ? "stub " : "") + "fn " + d.name + params + " -> " + format_type(*d.ret);
    case DK::Recipe:
      return "recipe " + d.name + (d.base.empty() || d.has_params ? params : "") + from_text(d);
    case DK::Part: {
      std::string out = "part " + d.name + (d.key ? "[each " + format_expr(*d.key) + "]" : "") + " = " + (d.value ? format_expr(*d.value) : "file " + d.label);
      for (const std::string& tag : d.names) out += " tag " + tag;
      if (!d.fields.empty()) out += " " + field_list(d.fields);
      if (d.target) out += " on " + format_expr(*d.target);
      return out;
    }
    case DK::Entry:
      return "show " + format_expr(*d.value) + (d.target ? " where " + d.bind + " = " + format_expr(*d.target) : "");
    case DK::Event:
      return "event " + d.name + (d.params.empty() ? " { }" : " { " + param_list(d.params) + " }");
    case DK::Face:
      return "face " + d.name;
    case DK::Kind:
      return std::string(d.behaviour ? "behaviour " : "kind ") + d.name + (d.whole ? " whole" : "") + from_text(d);
    case DK::Space:
      return "space " + d.name + params;
    case DK::State:
      return "state " + d.name + (d.whole ? " whole" : "") + from_text(d);
    case DK::Screen: {
      std::string on;
      if (d.ui_on == "screen") on = " on screen" + (d.ui_anchor.empty() ? "" : " " + d.ui_anchor);
      if (d.ui_on == "world") on = " on world at " + format_expr(*d.at) + (d.width ? " width " + format_expr(*d.width) : "");
      if (d.ui_on == "panel") on = " on panel " + d.ui_panel;
      if (!d.size_w.empty()) on += " size " + d.size_w + " by " + d.size_h;
      return "screen " + d.name + (d.whole ? " whole" : "") + on + (d.cond ? " when " + format_expr(*d.cond) : "");
    }
    case DK::Theme:
      return "theme";
    case DK::Style:
      return (d.ui_on == "theme" ? "" : "style ") + d.name + " = " + format_expr(*d.value);
    case DK::UiOn:
      return "on " + d.name + " = " + format_expr(*d.value);
    case DK::Widget: {
      if (d.name == "bar") return "bar " + d.label + " = " + format_expr(*d.value) + " of " + format_expr(*d.target);
      if (d.name == "slot")
        return "slot " + d.label + " = " + (d.target ? format_expr(*d.target) + " = " : "") + format_expr(*d.value) + (d.off ? " off " + format_expr(*d.off) : "") + (d.back ? " back" : "");
      if (d.name == "subtitle" || d.name == "tooltip") return d.name + " " + format_expr(*d.value);
      if (d.name == "chat") return "chat " + format_expr(*d.value) + (d.count.empty() ? "" : " rows " + d.count);
      std::string out = d.name + (d.bind.empty() ? "" : " " + d.bind);
      if (!d.count.empty()) out += (d.name == "scroll" ? " rows " : " cols ") + d.count;
      return out + (d.cond ? " when " + format_expr(*d.cond) : "");
    }
    case DK::Always:
      return "always " + format_expr(*d.value);
    case DK::Wear:
      return "wear " + d.name + ": " + d.bind + " = " + format_expr(*d.value);
    case DK::Vector:
      return "vector " + d.name + " " + d.label + " = " + format_expr(*d.value);
    case DK::Target:
      return "target " + d.name + (d.filter.empty() ? "" : " " + d.filter);
    case DK::Require:
      return "require " + d.name;
    case DK::LevelFile:
      return "level " + d.label;
    case DK::Fix: {
      std::string out = "fix " + format_expr(*d.value);
      if (d.target) out += " = " + format_expr(*d.target);
      for (const FieldInit& f : d.fields) out += " " + f.name + ": " + format_expr(*f.value);
      return out;
    }
    case DK::Key:
      return "key " + d.name + ": " + format_type(*d.type);
    case DK::Tier:
      return "tier " + d.tier;
    case DK::In:
      return "in " + d.name + ": " + format_type(*d.type);
    case DK::FaceField:
      return d.name + ": " + format_type(*d.type);
    case DK::Art:
      return "art " + d.name + " = " + format_expr(*d.value);
    case DK::Var:
      return "var " + d.name + ": " + format_type(*d.type) + " = " + format_expr(*d.value) + (d.save.empty() ? "" : " save " + d.save);
    case DK::Let:
      return "let " + d.name + " = " + format_expr(*d.value);
    case DK::Join:
      return "join " + d.name + " " + field_list(d.fields);
    case DK::Rule:
      return "rule " + d.name + (d.paused ? " paused" : "") + (d.every ? " every " + format_expr(*d.every) : "") + (d.cond ? " when " + format_expr(*d.cond) : "");
    case DK::On:
      return "on " + d.name + (d.region.empty() ? params : "(region " + d.region + ")") + (d.trigger_name.empty() ? "" : " trigger " + d.trigger_name) +
             (d.trigger_folder.empty() ? "" : " folder " + d.trigger_folder) + (d.trigger_off ? " off" : "") + (d.cond ? " when " + format_expr(*d.cond) : "");
    case DK::Draw:
      return std::string("draw ") + (d.draw_space ? "space " : "") + format_expr(*d.value) + clause_text(d);
    case DK::Show:
      return "show " + format_expr(*d.value) + clause_text(d);
    case DK::Home:
      return "home " + d.name + params + " = " + format_expr(*d.value);
    case DK::SpawnEach:
      return "spawn " + d.name + " each " + format_expr(*d.value) + " " + field_list(d.fields);
    case DK::Action:
      return "action " + d.name + (d.has_params ? params : "");
    case DK::Pause:
      return "pause when " + format_expr(*d.cond);
    case DK::Title:
      return "title " + format_expr(*d.value);
    case DK::Note:
      return "note " + format_expr(*d.value);
    case DK::Alert:
      return "alert " + format_expr(*d.value);
    case DK::Text:
      return "text " + format_expr(*d.value);
    case DK::Tabs: {
      std::string out = "tabs " + d.name + " { ";
      for (size_t i = 0; i < d.tabs.size(); i += 1) out += (i > 0 ? ", " : "") + d.tabs[i].name + " " + d.tabs[i].label;
      return out + " }";
    }
    case DK::Table:
    case DK::List:
      return std::string(d.kind == DK::Table ? "table " : "list ") + d.name + clause_text(d);
    case DK::Button:
      return "button " + d.label + " = " + (d.target ? format_expr(*d.target) + " = " : "") + format_expr(*d.value) +
             (d.off ? " off " + format_expr(*d.off) : "") + (d.back ? " back" : "");
    case DK::Each:
      return "each " + d.bind + " in " + format_expr(*d.value) + " key " + format_expr(*d.key);
    case DK::Column:
      return "column " + d.label + " = " + format_expr(*d.value);
    case DK::Cells:
      return "cells " + format_expr(*d.value);
    case DK::Keep: {
      std::string out = "keep ";
      for (size_t i = 0; i < d.keeps.size(); i += 1) out += (i > 0 ? ", " : "") + d.keeps[i].target + " " + d.keeps[i].count;
      return out;
    }
    case DK::Item:
      return "item " + d.name + params + " = " + format_expr(*d.value);
    case DK::Level:
      return "level " + d.name + " = " + format_expr(*d.value);
    case DK::Identity:
      return "identity = " + format_expr(*d.value);
    case DK::Override:
      if (d.how == "in") return d.name + " in " + format_expr(*d.value) + ".." + format_expr(*d.else_value);
      return d.name + " " + d.how + " " + format_expr(*d.value);
  }
  return "";
}

std::string format_module(const Module& module) {
  Writer w;
  g_writing = true;
  bool first = w.decls(module.decls, 0);
  w.comments(module.closing, 0, first);
  g_writing = false;
  return w.take();
}

}  // namespace molten
