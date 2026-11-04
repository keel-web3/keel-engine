// molten lint. Names and layout come from the source and the folders; the code rules read what the checker
// resolved. A fix is offered only when it's mechanical: every use is known, and nothing outside the Molten
// (a replay, a run, a host file, a save) names what changes.
#include "lint.hpp"
#include "weights.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

#include "check.hpp"
#include "format.hpp"
#include "activity.hpp"
#include "json.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "tools.hpp"

namespace molten {

namespace fs = std::filesystem;

namespace {

// --- Words: every identifier in a file, with where it is, including those inside a string's {...}. ---

struct Word {
  std::string text;
  Span span;
};

void interpolated(const Token& t, int file, std::vector<Word>& out) {
  const std::string& s = t.text;
  for (size_t i = 1; i + 1 < s.size(); i += 1) {
    if (s[i] == '\\') {
      i += 1;
      continue;
    }
    if (s[i] != '{') continue;
    size_t j = i + 1;
    int depth = 1;
    while (j + 1 < s.size()) {
      if (s[j] == '{') depth += 1;
      if (s[j] == '}' && --depth == 0) break;
      j += 1;
    }
    Diagnostics quiet;
    Lexed inner = lex(s.substr(i + 1, j - i - 1), file, quiet, t.span.line, t.span.col + static_cast<int>(i) + 1);
    for (const Token& w : inner.tokens) {
      if (w.kind == Tok::Ident) out.push_back({w.text, w.span});
    }
    i = j;
  }
}

std::vector<Word> words_of(const std::string& text, int file) {
  Diagnostics quiet;
  Lexed lexed = lex(text, file, quiet);
  std::vector<Word> out;
  for (const Token& t : lexed.tokens) {
    if (t.kind == Tok::Ident) out.push_back({t.text, t.span});
    if (t.kind == Tok::Str) interpolated(t, file, out);
  }
  return out;
}

bool before(const Span& a, const Span& b) { return a.line < b.line || (a.line == b.line && a.col < b.col); }

// --- Styles. ---

enum class Style { Lower, Camel, Const };

bool all_of(const std::string& s, const std::function<bool(char)>& ok) {
  return std::all_of(s.begin(), s.end(), [&](char c) { return ok(c); });
}
bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool fits(const std::string& s, Style style) {
  if (s.empty()) return true;
  if (s.size() == 1) return std::isalpha(static_cast<unsigned char>(s[0])) != 0;
  switch (style) {
    case Style::Lower:
      return is_lower(s[0]) && all_of(s, [](char c) { return is_lower(c) || is_digit(c) || c == '_'; });
    case Style::Camel:
      return is_upper(s[0]) && all_of(s, [](char c) { return is_lower(c) || is_upper(c) || is_digit(c); });
    case Style::Const:
      return is_upper(s[0]) && all_of(s, [](char c) { return is_upper(c) || is_digit(c) || c == '_'; });
  }
  return true;
}

// shipRole, ShipRole, SHIP_ROLE and ship_role are the same two words.
std::vector<std::string> split_words(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (size_t i = 0; i < s.size(); i += 1) {
    char c = s[i];
    if (c == '_') {
      if (!cur.empty()) out.push_back(cur);
      cur.clear();
      continue;
    }
    bool boundary = !cur.empty() && is_upper(c) &&
                    (is_lower(cur.back()) || is_digit(cur.back()) || (i + 1 < s.size() && is_lower(s[i + 1]) && is_upper(cur.back())));
    if (boundary) {
      out.push_back(cur);
      cur.clear();
    }
    cur += c;
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

std::string restyle(const std::string& s, Style style) {
  std::string out;
  for (std::string w : split_words(s)) {
    for (char& c : w) c = static_cast<char>(style == Style::Const ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c)));
    if (style == Style::Camel) {
      w[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(w[0])));
    } else if (!out.empty()) {
      out += "_";
    }
    out += w;
  }
  return out;
}

const char* style_name(Style s) { return s == Style::Lower ? "lower_snake" : s == Style::Camel ? "UpperCamel" : "UPPER_SNAKE"; }
Code style_code(Style s) { return s == Style::Lower ? Code::MOL0711 : s == Style::Camel ? Code::MOL0710 : Code::MOL0712; }

// Words a rename can't take: Molten's own.
bool reserved(const std::string& w) {
  static const std::set<std::string> words = {
      "module", "use", "const", "type", "fn", "shader", "event", "face", "kind", "recipe", "space", "state", "screen", "anim", "target",
      "stub", "show", "always", "vector", "fix", "key", "tier", "in", "art", "var", "let", "join", "rule", "on", "draw", "home", "spawn",
      "action", "pause", "title", "note", "tabs", "table", "list", "alert", "button", "text", "each", "column", "cells", "keep", "item",
      "identity", "level", "part", "wear", "if", "else", "for", "return", "when", "every", "where", "send", "end", "lose", "fold", "sum",
      "product", "least", "most", "and", "or", "xor", "div", "rem", "mut", "whole", "paused", "save", "back", "off", "tag", "at", "rank",
      "file", "as", "self", "none", "true", "false", "tick", "TICK", "input", "inf", "nan", "any", "zeros", "core", "feature", "detail",
      "wrap", "clamp", "trunc", "floor", "ceil", "round", "near", "known", "wraps", "saturates", "exact", "step", "from", "num", "int",
      "real", "bool", "u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64", "q4", "q8", "now", "entropy"};
  return words.count(w) != 0;
}

// --- Where names are declared. ---

struct Site {
  std::string name;
  int file = 0;
  Span at;          // The name itself.
  Style style = Style::Lower;
  const char* what = "";
  bool exempt = false;  // A stub: the engine owns the name.
  bool keyed = false;   // A save keys on it.
  const Decl* decl = nullptr;  // The declaration it names, when it's one; null for a parameter or local.
};

struct Index {
  std::vector<std::vector<Word>> words;  // Per project file.
  std::vector<Site> sites;
};

class Sites {
 public:
  explicit Sites(Index& index) : x_(index) {}

  void module(const Module& m) {
    keyed_ = false;
    kinds_.clear();
    for (const DeclP& d : m.decls) {
      if (d->kind == DK::Kind) kinds_.insert(d->name);
    }
    for (const DeclP& d : m.decls) saves(*d);
    for (const DeclP& d : m.decls) decl(*d, d->stub);
  }

 private:
  std::set<std::string> kinds_;

  void saves(const Decl& d) {
    if (!d.save.empty()) keyed_ = true;
    for (const DeclP& m : d.members) saves(*m);
  }

  // The first word `name` at or after `from`, in that file.
  bool find(int file, const std::string& name, const Span& from, Span& at) const {
    if (file < 0 || static_cast<size_t>(file) >= x_.words.size()) return false;
    for (const Word& w : x_.words[static_cast<size_t>(file)]) {
      if (w.text == name && !before(w.span, from)) {
        at = w.span;
        return true;
      }
    }
    return false;
  }

  void site(const std::string& name, const Span& from, Style style, const char* what, bool exempt, bool keyed = false) {
    if (name.empty()) return;
    Span at;
    if (!find(from.file, name, from, at)) return;
    x_.sites.push_back({name, from.file, at, style, what, exempt, keyed});
  }

  void params(const Decl& d, bool exempt) {
    for (const Param& p : d.params) site(p.name, p.span, Style::Lower, d.kind == DK::Event ? "event field" : "parameter", exempt);
    for (const Param& p : d.params) {
      expr(p.low.get(), exempt);
      expr(p.high.get(), exempt);
      expr(p.fallback.get(), exempt);
    }
  }

  void decl(const Decl& d, bool exempt) {
    exempt = exempt || d.stub;
    bool keyed = keyed_;
    size_t first = x_.sites.size();
    switch (d.kind) {
      case DK::Kind: site(d.name, d.span, Style::Camel, "kind", exempt, keyed); break;
      case DK::Face: site(d.name, d.span, Style::Camel, "face", exempt); break;
      case DK::Screen: site(d.name, d.span, Style::Camel, "screen", exempt); break;
      case DK::TypeStruct: site(d.name, d.span, Style::Camel, "type", exempt, keyed); break;
      case DK::TypeEnum: {
        site(d.name, d.span, Style::Camel, "type", exempt, keyed);
        Span from = d.span;
        for (const std::string& member : d.names) {
          Span at;
          // A member named after a kind is a link to it (a tech tree's `requires`, M21), so it's the kind's name.
          if (member == "none" || kinds_.count(member) != 0 || !find(d.span.file, member, from, at)) continue;
          x_.sites.push_back({member, d.span.file, at, Style::Lower, "enum member", exempt, keyed});
          from = at;
        }
        break;
      }
      case DK::Const: site(d.name, d.span, Style::Const, "const", exempt); break;
      case DK::Fn: site(d.name, d.span, Style::Lower, d.shader ? "shader" : "fn", exempt); break;
      case DK::Recipe: site(d.name, d.span, Style::Lower, "recipe", exempt); break;
      case DK::Event: site(d.name, d.span, Style::Lower, "event", exempt); break;
      case DK::State: site(d.name, d.span, Style::Lower, "state", exempt, keyed); break;
      case DK::Space: site(d.name, d.span, Style::Lower, "space", exempt); break;
      case DK::Anim: site(d.name, d.span, Style::Lower, "anim", exempt); break;
      case DK::Rule: site(d.name, d.span, Style::Lower, "rule", exempt); break;
      case DK::Var: site(d.name, d.span, Style::Lower, "var", exempt, keyed); break;
      case DK::Let: site(d.name, d.span, Style::Lower, "let", exempt); break;
      case DK::In: site(d.name, d.span, Style::Lower, "in field", exempt, keyed); break;
      case DK::Key: site(d.name, d.span, Style::Lower, "key", exempt, keyed); break;
      case DK::Art: site(d.name, d.span, Style::Lower, "art", exempt); break;
      case DK::Level: site(d.name, d.span, Style::Lower, "level", exempt); break;
      case DK::Action: site(d.name, d.span, Style::Lower, "action", exempt); break;
      case DK::Item: site(d.name, d.span, Style::Lower, "item", exempt); break;
      case DK::Home: site(d.name, d.span, Style::Lower, "home", exempt); break;
      case DK::FaceField: site(d.name, d.span, Style::Lower, "field", exempt, keyed); break;
      case DK::Vector: site(d.name, d.span, Style::Lower, "vector", exempt); break;
      case DK::Tabs: {
        site(d.name, d.span, Style::Lower, "tabs", exempt);
        for (const Tab& t : d.tabs) site(t.name, d.span, Style::Lower, "tab", exempt);
        break;
      }
      case DK::Each: site(d.bind, d.span, Style::Lower, "local", exempt); break;
      case DK::Part: {
        Span from = d.span;
        std::stringstream path(d.name);
        for (std::string segment; std::getline(path, segment, '.');) {
          Span at;
          if (!find(d.span.file, segment, from, at)) break;
          x_.sites.push_back({segment, d.span.file, at, Style::Lower, "part", exempt, false});
          from = at;
        }
        break;
      }
      case DK::Entry:
        if (!d.bind.empty()) site(d.bind, d.span, Style::Lower, "local", exempt);
        break;
      default: break;
    }
    if (x_.sites.size() > first && x_.sites[first].name == d.name) x_.sites[first].decl = &d;
    params(d, exempt);
    for (const DeclP& m : d.members) decl(*m, exempt);
    for (const Expr* e : {d.value.get(), d.cond.get(), d.every.get(), d.at.get(), d.else_value.get(), d.key.get(), d.off.get(), d.target.get()}) expr(e, exempt);
    block(d.body, exempt);
  }

  void block(const Block& b, bool exempt) {
    for (const StmtP& s : b.stmts) stmt(*s, exempt);
  }

  void stmt(const Stmt& s, bool exempt) {
    if (s.kind == SK::Let) site(s.name, s.span, Style::Lower, "local", exempt);
    if (s.kind == SK::For) site(s.name, s.span, Style::Lower, "local", exempt);
    expr(s.a.get(), exempt);
    expr(s.b.get(), exempt);
    for (const FieldInit& f : s.fields) expr(f.value.get(), exempt);
    block(s.then_block, exempt);
    block(s.else_block, exempt);
  }

  void expr(const Expr* e, bool exempt) {
    if (e == nullptr) return;
    if (e->kind == EK::Fold || e->kind == EK::Arrow) {
      site(e->bind, e->span, Style::Lower, "local", exempt);
      if (!e->acc.empty()) site(e->acc, e->span, Style::Lower, "local", exempt);
    }
    for (const ExprP& k : e->kids) expr(k.get(), exempt);
    for (const ExprP& k : e->parts) expr(k.get(), exempt);
  }

  Index& x_;
  bool keyed_ = false;
};

Index index_of(const Project& p) {
  Index x;
  for (size_t i = 0; i < p.files.size(); i += 1) x.words.push_back(words_of(p.files[i].text, static_cast<int>(i)));
  Sites sites(x);
  for (const auto& m : p.modules) sites.module(*m);
  return x;
}

std::string read_text(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

bool has_word(const std::string& text, const std::string& word) {
  auto ident = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; };
  for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
    bool left = at == 0 || !ident(text[at - 1]);
    bool right = at + word.size() >= text.size() || !ident(text[at + word.size()]);
    if (left && right) return true;
  }
  return false;
}

// The folders the project's files sit in: where replays, runs, hosts and other modules beside them live.
std::set<std::string> folders_of(const Project& p) {
  std::set<std::string> out;
  for (const SourceFile& f : p.files) {
    fs::path dir = fs::path(f.path).parent_path();
    out.insert(dir.empty() ? "." : dir.string());
  }
  return out;
}

bool loaded(const Project& p, const fs::path& file) {
  std::error_code ec;
  for (const SourceFile& f : p.files) {
    if (fs::equivalent(f.path, file, ec)) return true;
  }
  return false;
}

// What outside the loaded Molten names `word`: a replay, a run, a host file, or a module nothing loaded.
std::string named_outside(const Project& p, const std::string& word) {
  std::error_code ec;
  // The files beside the loaded ones, and in a project every file under molten.json's folder: its host, replays and tools.
  std::vector<fs::directory_entry> files;
  std::set<std::string> seen;
  auto keep = [&](const fs::directory_entry& e) {
    if (e.is_regular_file(ec) && seen.insert(fs::absolute(e.path(), ec).lexically_normal().string()).second) files.push_back(e);
  };
  for (const std::string& dir : folders_of(p)) {
    for (const auto& entry : fs::directory_iterator(dir, ec)) keep(entry);
  }
  for (const SourceFile& f : p.files) {
    if (!f.requested) continue;
    ProjectFile pf = find_project_file(f.path);
    if (pf.found && pf.error.empty() && !pf.dir.empty()) {
      fs::recursive_directory_iterator it(pf.dir, fs::directory_options::skip_permission_denied, ec), end;
      for (; !ec && it != end; it.increment(ec)) {
        std::string name = it->path().filename().string();
        if (it->is_directory(ec)) {
          if (name.empty() || name[0] == '.' || name == "build" || name == "node_modules" || from_module_path(pf, it->path().string() + "/x")) it.disable_recursion_pending();
          continue;
        }
        keep(*it);
      }
    }
    break;
  }
  {
    for (const auto& entry : files) {
      std::string name = entry.path().filename().string();
      auto ends = [&](const std::string& tail) { return name.size() >= tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0; };
      bool side = ends(".replay.json") || ends(".run.json") || ends(".hpp") || ends(".cpp") || ends(".ts") || ends(".js");
      if (ends(".mol")) {
        if (loaded(p, entry.path())) continue;
        for (const Word& w : words_of(read_text(entry.path().string()), 0)) {
          if (w.text == word) return entry.path().string() + " isn't loaded here and says `" + word + "`";
        }
        continue;
      }
      if (side && has_word(read_text(entry.path().string()), word)) return entry.path().string() + " names `" + word + "`, and lint can't change it safely";
    }
  }
  return "";
}

std::string span_text(const Span& s) { return std::to_string(s.line) + ":" + std::to_string(s.col); }

}  // namespace

std::vector<std::vector<NameWord>> project_words(const Project& project) {
  std::vector<std::vector<NameWord>> out;
  for (size_t i = 0; i < project.files.size(); i += 1) {
    out.emplace_back();
    for (const Word& w : words_of(project.files[i].text, static_cast<int>(i))) out.back().push_back({w.text, w.span});
  }
  return out;
}

std::vector<NameSite> project_sites(const Project& project) {
  std::vector<NameSite> out;
  for (const Site& s : index_of(project).sites) out.push_back({s.name, s.file, s.at, s.decl, s.what});
  return out;
}

RenamePlan plan_rename(const Project& project, const std::string& from, const std::string& to) {
  RenamePlan plan;
  Index x = index_of(project);
  std::vector<const Site*> declared;
  for (const Site& s : x.sites) {
    if (s.name == from) declared.push_back(&s);
  }
  if (declared.empty()) {
    plan.blocked = "`" + from + "` isn't declared in this project";
    return plan;
  }
  if (declared.size() > 1) {
    std::string where;
    for (const Site* s : declared) where += (where.empty() ? "" : ", ") + project.files[static_cast<size_t>(s->file)].path + ":" + span_text(s->at);
    plan.blocked = "`" + from + "` names " + std::to_string(declared.size()) + " things here (" + where + "), so which use is which isn't mechanical";
    return plan;
  }
  const Site& site = *declared[0];
  if (site.exempt) {
    plan.blocked = "`" + from + "` is a stub, and the engine owns its name";
    return plan;
  }
  if (site.keyed) {
    plan.blocked = "a save in this module keys on `" + from + "`, so renaming it would orphan saved games";
    return plan;
  }
  if (to.empty() || reserved(to) || !(std::isalpha(static_cast<unsigned char>(to[0])) || to[0] == '_')) {
    plan.blocked = "`" + to + "` can't be a name";
    return plan;
  }
  for (const auto& words : x.words) {
    for (const Word& w : words) {
      if (w.text == to) {
        plan.blocked = "`" + to + "` is already a name here";
        return plan;
      }
    }
  }
  if (std::string outside = named_outside(project, from); !outside.empty()) {
    plan.blocked = outside;
    return plan;
  }
  for (size_t f = 0; f < x.words.size(); f += 1) {
    for (const Word& w : x.words[f]) {
      if (w.text != from) continue;
      // A module path's files belong to another project: its own lint renames them, never this one's.
      if (project.files[f].external) {
        plan.edits.clear();
        plan.blocked = "`" + from + "` is also in " + project.files[f].path + ", which comes from a module path, and lint doesn't edit those";
        return plan;
      }
      plan.edits.push_back({project.files[f].path, w.span, to});
    }
  }
  return plan;
}

std::string apply_edits_to(const std::string& text, const std::vector<Edit>& edits) {
  std::vector<size_t> starts = {0};
  for (size_t i = 0; i < text.size(); i += 1) {
    if (text[i] == '\n') starts.push_back(i + 1);
  }
  auto offset = [&](int line, int col) {
    if (line < 1) return size_t(0);
    if (static_cast<size_t>(line) > starts.size()) return text.size();
    return std::min(text.size(), starts[static_cast<size_t>(line) - 1] + static_cast<size_t>(col - 1));
  };
  std::vector<Edit> sorted = edits;
  std::sort(sorted.begin(), sorted.end(), [](const Edit& a, const Edit& b) { return before(b.span, a.span); });
  std::string out = text;
  for (const Edit& e : sorted) {
    size_t a = offset(e.span.line, e.span.col), b = offset(e.span.end_line, e.span.end_col);
    out.replace(a, b - a, e.text);
  }
  return out;
}

bool apply_edits(const std::vector<Edit>& edits) {
  std::map<std::string, std::vector<Edit>> by_file;
  for (const Edit& e : edits) by_file[e.file].push_back(e);
  for (const auto& [file, list] : by_file) {
    std::string text = read_text(file);
    std::string out = apply_edits_to(text, list);
    // A file that was in the one format stays in it.
    Diagnostics quiet;
    auto before_fmt = parse_module(text, 0, quiet);
    bool was_formatted = before_fmt && format_module(*before_fmt) == text;
    if (was_formatted) {
      auto after = parse_module(out, 0, quiet);
      if (after) out = format_module(*after);
    }
    std::ofstream o(file, std::ios::binary);
    if (!o) return false;
    o << out;
  }
  return true;
}

std::vector<std::string> expand_paths(const std::vector<std::string>& paths) {
  std::vector<std::string> out;
  std::error_code ec;
  for (const std::string& p : paths) {
    if (fs::is_directory(p, ec)) {
      for (const std::string& f : mol_files_under(p)) out.push_back(f);
    } else {
      out.push_back(p);
    }
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

namespace {

// --- The rules. ---

class Linter {
 public:
  Linter(LintRun& run, const LintLevels& levels) : r_(run), levels_(levels) {}

  void naming(const Index& x) {
    for (const Site& s : x.sites) {
      if (s.exempt || !requested(s.file) || fits(s.name, s.style)) continue;
      std::string want = restyle(s.name, s.style);
      LintItem item = make(style_code(s.style), s.at, "`" + s.name + "` is a " + s.what + ", and a " + s.what + " is " + style_name(s.style) + ": `" + want + "`");
      RenamePlan plan = plan_rename(r_.project, s.name, want);
      item.edits = plan.edits;
      item.blocked = plan.blocked;
      add(item);
    }
  }

  void modules() {
    for (const auto& m : r_.project.modules) {
      if (!requested(m->file)) continue;
      const Decl* line = nullptr;
      for (const DeclP& d : m->decls) {
        if (d->kind == DK::Module) line = d.get();
      }
      if (line == nullptr) continue;
      std::stringstream path(m->name);
      bool bad = false;
      for (std::string segment; std::getline(path, segment, '.');) bad = bad || !fits(segment, Style::Lower) || (segment.size() == 1 && !is_lower(segment[0]));
      if (bad) {
        std::string want;
        std::stringstream again(m->name);
        for (std::string segment; std::getline(again, segment, '.');) want += (want.empty() ? "" : ".") + restyle(segment, Style::Lower);
        LintItem item = make(Code::MOL0701, line->span, "module `" + m->name + "` would be `" + want + "`");
        item.blocked = "a module's name is its KEEL module id, so renaming one is the owner's call";
        add(item);
      }
      layout(*m, *line);
    }
  }

  void layout(const Module& m, const Decl& line) {
    const std::string& file = r_.project.files[static_cast<size_t>(m.file)].path;
    fs::path at(file);
    std::string last = m.name.substr(m.name.rfind('.') == std::string::npos ? 0 : m.name.rfind('.') + 1);
    const ProjectFile& pf = r_.layout;
    if (pf.found && pf.error.empty()) {
      std::error_code ec;
      fs::path root = fs::absolute(pf.root, ec).lexically_normal();
      fs::path rel = fs::absolute(at, ec).lexically_normal().lexically_relative(root);
      if (rel.empty() || *rel.begin() == "..") {
        add(make(Code::MOL0704, line.span, file + " isn't under the project's root, " + pf.root));
        return;
      }
      bool folder_bad = false;
      for (auto part = rel.begin(); part != rel.end(); ++part) {
        if (std::next(part) == rel.end()) break;
        if (!fits(part->string(), Style::Lower) || !is_lower(part->string()[0])) {
          add(make(Code::MOL0702, line.span, "folder `" + part->string() + "` would be `" + restyle(part->string(), Style::Lower) + "`"));
          folder_bad = true;
        }
      }
      if (folder_bad) return;
      std::string want = module_path(pf, m.name);
      if (want.empty()) {
        add(make(Code::MOL0704, line.span, "module `" + m.name + "` doesn't start with the project's prefix, `" + pf.prefix + "`"));
        return;
      }
      if (fs::absolute(want, ec).lexically_normal() != fs::absolute(at, ec).lexically_normal()) {
        bool same_folder = fs::absolute(want, ec).lexically_normal().parent_path() == fs::absolute(at, ec).lexically_normal().parent_path();
        LintItem item = make(same_folder ? Code::MOL0703 : Code::MOL0704, line.span,
                             same_folder ? "module `" + m.name + "` is in " + at.filename().string() + ", and lives in " + fs::path(want).filename().string()
                                         : "module `" + m.name + "` lives at " + want);
        move(item, file, want);
        add(item);
      }
      return;
    }
    if (at.stem().string() != last) {
      std::string want = (at.parent_path() / (last + ".mol")).string();
      LintItem item = make(Code::MOL0703, line.span, "module `" + m.name + "` is in " + at.filename().string() + ", and lives in " + last + ".mol");
      move(item, file, want);
      add(item);
    }
  }

  void move(LintItem& item, const std::string& from, const std::string& to) {
    std::error_code ec;
    std::string stem = fs::path(from).stem().string();
    if (!fits(fs::path(to).stem().string(), Style::Lower)) {
      item.blocked = "the module's own name isn't lower_snake yet";
      return;
    }
    if (fs::exists(to, ec)) {
      item.blocked = to + " is already there";
      return;
    }
    // A host file, replay or run is found by its entry's name, so a move would cut it off.
    fs::path dir = fs::path(from).parent_path();
    // And the project's host folder, where the same names are found first.
    const ProjectFile& pf = r_.layout;
    if (pf.found && pf.error.empty() && !pf.host.empty()) {
      for (const auto& entry : fs::directory_iterator(pf.host, ec)) {
        std::string name = entry.path().filename().string();
        if (name.rfind(stem + ".", 0) == 0 && entry.path().extension() != ".mol") {
          item.blocked = name + " in " + pf.host + " goes with " + fs::path(from).filename().string() + " by name";
          return;
        }
      }
    }
    for (const auto& entry : fs::directory_iterator(dir.empty() ? fs::path(".") : dir, ec)) {
      std::string name = entry.path().filename().string();
      if (name != fs::path(from).filename().string() && name.rfind(stem + ".", 0) == 0) {
        item.blocked = name + " goes with " + fs::path(from).filename().string() + " by name";
        return;
      }
      if (name.size() > 5 && (name.find(".replay.json") != std::string::npos || name.find(".run.json") != std::string::npos) &&
          read_text(entry.path().string()).find(fs::path(from).filename().string()) != std::string::npos) {
        item.blocked = name + " names " + fs::path(from).filename().string();
        return;
      }
    }
    item.moves.push_back({from, to});
  }

  void consts(const Index& x) {
    std::map<std::string, int> uses;
    auto count = [&](const std::vector<Word>& words) {
      for (const Word& w : words) uses[w.text] += 1;
    };
    for (const auto& words : x.words) count(words);
    std::error_code ec;
    for (const std::string& dir : folders_of(r_.project)) {
      for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.path().extension() == ".mol" && !loaded(r_.project, entry.path())) count(words_of(read_text(entry.path().string()), 0));
      }
    }
    for (const auto& m : r_.project.modules) {
      if (!requested(m->file)) continue;
      for (const DeclP& d : m->decls) {
        if (d->kind != DK::Const || d->stub || uses[d->name] > 1) continue;
        LintItem item = make(Code::MOL0720, d->span, "nothing reads `" + d->name + "`");
        if (std::string outside = named_outside(r_.project, d->name); !outside.empty()) continue;
        int first = d->leading.empty() ? d->span.line : d->leading.front().line;
        int last = d->value ? d->value->span.end_line : d->span.end_line;
        item.edits.push_back({r_.project.files[static_cast<size_t>(m->file)].path, Span{m->file, first, 1, last + 1, 1}, ""});
        add(item);
      }
    }
  }

  void uses(const Index& x) {
    for (const auto& m : r_.project.modules) {
      if (!requested(m->file)) continue;
      std::set<int> use_lines;
      for (const DeclP& d : m->decls) {
        if (d->kind == DK::Use) use_lines.insert(d->span.line);
      }
      std::set<std::string> said;
      for (const Word& w : x.words[static_cast<size_t>(m->file)]) {
        if (use_lines.count(w.span.line) == 0) said.insert(w.text);
      }
      for (const DeclP& d : m->decls) {
        if (d->kind != DK::Use) continue;
        const Module* home = nullptr;
        for (const auto& other : r_.project.modules) {
          if (other->name == d->name) home = other.get();
        }
        if (home == nullptr) continue;  // A stub module, or one check reports.
        bool brings = false, named = said.count(home->short_name) != 0;
        for (const DeclP& h : home->decls) {
          DK k = h->kind;
          if (k == DK::Kind || k == DK::State || k == DK::Screen || k == DK::Space || k == DK::Entry || k == DK::Target || k == DK::Always || k == DK::Vector) brings = true;
          if (k == DK::Use || k == DK::Module) continue;
          std::string first = h->name.substr(0, h->name.find('.'));
          if (said.count(first) != 0) named = true;
          for (const std::string& member : h->names) named = named || said.count(member) != 0;
        }
        if (brings || named) continue;
        LintItem item = make(Code::MOL0721, d->span, "nothing here names anything in `" + d->name + "`");
        item.edits.push_back({r_.project.files[static_cast<size_t>(m->file)].path, Span{m->file, d->span.line, 1, d->span.line + 1, 1}, ""});
        add(item);
      }
    }
  }

  void rules() {
    for (const auto& m : r_.project.modules) {
      if (!requested(m->file)) continue;
      for (const DeclP& d : m->decls) walk_rules(*d);
    }
  }

  void bad_project_file() {
    if (!r_.layout.found || r_.layout.error.empty()) return;
    Diagnostic d{Code::MOL0730, Span{}, r_.layout.path + ": " + r_.layout.error};
    LintItem item;
    item.d = d;
    item.file = r_.layout.path;
    item.d.span.file = -1;
    add(item);
  }

  LintItem make(Code code, const Span& span, const std::string& message) {
    LintItem item;
    item.d = Diagnostic{code, span, message};
    item.file = span.file >= 0 && static_cast<size_t>(span.file) < r_.project.files.size() ? r_.project.files[static_cast<size_t>(span.file)].path : "";
    return item;
  }

  // Lint codes are warnings until someone denies them. A named code beats "all", and the command line beats the file.
  void add(LintItem item) {
    std::string code = catalog_entry(item.d.code).name;
    int level = 1;  // 0 off, 1 warning, 2 error
    const ProjectFile& pf = r_.layout;
    bool use_file = pf.found && pf.error.empty();
    if (use_file && pf.deny.count("all")) level = 2;
    if (use_file && pf.allow.count("all")) level = 0;
    if (levels_.deny.count("all")) level = 2;
    if (levels_.allow.count("all")) level = 0;
    if (use_file && pf.deny.count(code)) level = 2;
    if (use_file && pf.allow.count(code)) level = 0;
    if (levels_.deny.count(code)) level = 2;
    if (levels_.allow.count(code)) level = 0;
    if (item.d.code == Code::MOL0730) level = 2;
    if (level == 0) return;
    item.error = level == 2;
    r_.items.push_back(std::move(item));
  }

 private:
  bool requested(int file) const { return file >= 0 && static_cast<size_t>(file) < r_.project.files.size() && r_.project.files[static_cast<size_t>(file)].requested; }

  void walk_rules(const Decl& d) {
    if (d.kind == DK::Rule && !d.body.stmts.empty()) {
      bool reads = world(d.cond.get()) || world(d.every.get());
      for (const StmtP& s : d.body.stmts) reads = reads || world(*s);
      if (!reads) add(make(Code::MOL0722, d.span, "rule `" + d.name + "` reads no row, tick, input or event"));
    }
    for (const DeclP& m : d.members) walk_rules(*m);
  }

  // Whether an expression reads anything that changes from tick to tick.
  static bool world(const Expr* e) {
    if (e == nullptr) return false;
    if (e->kind == EK::Self) return true;
    if (e->kind == EK::Call && e->ref == Ref::Builtin && e->text == "entropy") return true;
    if (e->kind == EK::Name) {
      switch (e->ref) {
        case Ref::Const: case Ref::Fn: case Ref::Enum: case Ref::Cast: case Ref::Recipe: case Ref::Local: case Ref::Stub: break;
        case Ref::Builtin:
          if (e->text == "tick" || e->text == "now") return true;
          break;
        default: return true;
      }
    }
    for (size_t i = 0; i < e->kids.size(); i += 1) {
      // A call's own name is what it calls, not a read; a fn is pure.
      if (i == 0 && e->kind == EK::Call && e->kids[0]->kind == EK::Name) continue;
      if (world(e->kids[i].get())) return true;
    }
    for (const ExprP& k : e->parts) {
      if (world(k.get())) return true;
    }
    return false;
  }

  static bool world(const Stmt& s) {
    // What an assignment writes isn't read, but an index into it is.
    if (s.kind == SK::Assign) {
      const Expr* target = s.a.get();
      while (target != nullptr && (target->kind == EK::Field || target->kind == EK::Index)) {
        if (target->kind == EK::Index && world(target->kids.size() > 1 ? target->kids[1].get() : nullptr)) return true;
        target = target->kids.empty() ? nullptr : target->kids[0].get();
      }
    } else if (world(s.a.get())) {
      return true;
    }
    if (world(s.b.get())) return true;
    for (const FieldInit& f : s.fields) {
      if (world(f.value.get())) return true;
    }
    for (const StmtP& t : s.then_block.stmts) {
      if (world(*t)) return true;
    }
    for (const StmtP& t : s.else_block.stmts) {
      if (world(*t)) return true;
    }
    return false;
  }

  LintRun& r_;
  const LintLevels& levels_;
};

}  // namespace

namespace {

bool writes_weights(const std::vector<DeclP>& decls) {
  for (const DeclP& d : decls) {
    if (d->weight >= 0 || d->need || d->group != 0 || writes_weights(d->members)) return true;
  }
  return false;
}

bool writes_weights(const Project& p) {
  for (const auto& m : p.modules) {
    if (writes_weights(m->decls)) return true;
  }
  return false;
}

}  // namespace

void lint_paths(const std::vector<std::string>& paths, const LintLevels& levels, LintRun& run) {
  run.layout = find_project_file(paths.empty() ? "." : paths[0]);
  Linter linter(run, levels);
  linter.bad_project_file();
  Diagnostics diags;
  std::vector<std::string> files = expand_paths(paths);
  // Only the project's own files: a module path inside the folder is used, not linted.
  files.erase(std::remove_if(files.begin(), files.end(), [&](const std::string& f) { return from_module_path(run.layout, f); }), files.end());
  run.loaded = load_project(files, run.project, diags);
  if (run.loaded) check_project(run.project, diags);
  diags.sort();
  bool errors = false;
  for (const Diagnostic& d : diags.all()) {
    size_t file = static_cast<size_t>(d.span.file);
    if (file >= run.project.files.size() || !run.project.files[file].requested) continue;
    if (d.code == Code::MOL0730) continue;  // bad_project_file says it, once.
    LintItem item;
    item.d = d;
    item.file = run.project.files[file].path;
    item.error = true;
    run.items.push_back(item);
    errors = true;
  }
  for (const Diagnostic& d : diags.all()) {
    size_t file = static_cast<size_t>(d.span.file);
    if (file >= run.project.files.size()) continue;
    if (!errors && run.unchecked.empty()) {
      run.unchecked = run.project.files[file].path + ":" + std::to_string(d.span.line) + ":" + std::to_string(d.span.col) + " " +
                      catalog_entry(d.code).name + " " + d.message;
    }
    errors = true;
  }
  if (!run.loaded) return;
  Index x = index_of(run.project);
  linter.modules();
  linter.naming(x);
  run.checked = !errors;
  if (run.checked) {
    linter.consts(x);
    linter.uses(x);
    linter.rules();
  }
  // A game that writes levels or `need` hears what its pipelines make of them as it's written: MOL0524, MOL0525 and
  // lint MOL0732. One that writes none (old tiers only) is checked by `molten check`, which plays every pipeline.
  if (run.checked && (writes_weights(run.project) || (run.layout.found && run.layout.says_weight))) {
    bool from_project = false;
    std::vector<const TargetProfile*> pipes = enabled_pipelines(files, "", from_project);
    if (!pipes.empty()) {
      SupportGrid grid = support_grid(files, pipes, false);
      // Only what molten.json enables stops a game: a file's sections alone name machines, they don't promise them.
      for (auto& [d, file] : from_project ? grid_problems(grid, false) : std::vector<std::pair<Diagnostic, std::string>>{}) {
        LintItem item;
        item.d = d;
        item.file = file;
        item.error = true;
        run.items.push_back(item);
      }
      for (auto& [d, file] : grid_problems(grid, true)) {
        LintItem item;
        item.d = d;
        item.file = file;
        linter.add(item);
      }
    }
  }
  std::stable_sort(run.items.begin(), run.items.end(), [](const LintItem& a, const LintItem& b) {
    if (a.file != b.file) return a.file < b.file;
    if (a.d.span.line != b.d.span.line) return a.d.span.line < b.d.span.line;
    return a.d.span.col < b.d.span.col;
  });
}

std::string lint_item_json(const LintItem& item) {
  const CatalogEntry& c = catalog_entry(item.d.code);
  auto span = [](const Span& s) {
    return "{\"line\":" + std::to_string(s.line) + ",\"col\":" + std::to_string(s.col) + ",\"endLine\":" + std::to_string(s.end_line) + ",\"endCol\":" + std::to_string(s.end_col) + "}";
  };
  std::string out = "{\"code\":" + json_string(c.name) + ",\"severity\":" + json_string(item.error ? "error" : "warning") + ",\"file\":" + json_string(item.file);
  out += ",\"span\":" + span(item.d.span);
  out += ",\"title\":" + json_string(c.title) + ",\"message\":" + json_string(item.d.message) + ",\"why\":" + json_string(c.why) + ",\"fix\":" + json_string(c.fix);
  out += std::string(",\"safe\":") + (c.safe ? "true" : "false");
  bool fixable = (!item.edits.empty() || !item.moves.empty()) && item.blocked.empty();
  if (code_is_lint(item.d.code)) {
    out += std::string(",\"applies\":") + (fixable ? "true" : "false");
    if (!item.blocked.empty()) out += ",\"blocked\":" + json_string(item.blocked);
    if (fixable) {
      out += ",\"edits\":[";
      for (size_t i = 0; i < item.edits.size(); i += 1) {
        out += std::string(i > 0 ? "," : "") + "{\"file\":" + json_string(item.edits[i].file) + ",\"span\":" + span(item.edits[i].span) + ",\"text\":" + json_string(item.edits[i].text) + "}";
      }
      out += "],\"moves\":[";
      for (size_t i = 0; i < item.moves.size(); i += 1) {
        out += std::string(i > 0 ? "," : "") + "{\"from\":" + json_string(item.moves[i].from) + ",\"to\":" + json_string(item.moves[i].to) + "}";
      }
      out += "]";
    }
  }
  return out + "}";
}

bool code_is_lint(Code code) { return std::string(catalog_entry(code).name).rfind("MOL07", 0) == 0; }

namespace {

std::set<std::string> code_list(const std::string& text) {
  std::set<std::string> out;
  std::stringstream s(text);
  for (std::string code; std::getline(s, code, ',');) {
    if (!code.empty()) out.insert(code);
  }
  return out;
}

void print_item(const LintItem& item) {
  const CatalogEntry& c = catalog_entry(item.d.code);
  if (item.d.span.file < 0) {
    std::printf("%s: %s: %s: %s\n", item.file.c_str(), item.error ? "error" : "warning", c.name, item.d.message.c_str());
  } else {
    std::printf("%s:%d:%d: %s: %s: %s\n", item.file.c_str(), item.d.span.line, item.d.span.col, item.error ? "error" : "warning", c.name, item.d.message.c_str());
  }
  std::printf("  why: %s\n  fix: %s\n", c.why, c.fix);
  if (!item.blocked.empty()) {
    std::printf("  not fixed: %s\n", item.blocked.c_str());
  } else if (!item.edits.empty() || !item.moves.empty()) {
    std::set<std::string> files;
    for (const Edit& e : item.edits) files.insert(e.file);
    std::string what;
    if (!item.edits.empty()) what += std::to_string(item.edits.size()) + " edit" + (item.edits.size() == 1 ? "" : "s") + " in " + std::to_string(files.size()) + " file" + (files.size() == 1 ? "" : "s");
    for (const Move& m : item.moves) what += (what.empty() ? "" : ", ") + std::string("move ") + m.from + " to " + m.to;
    std::printf("  --fix: %s\n", what.c_str());
  }
}

std::string key_of(const LintItem& item) { return std::string(catalog_entry(item.d.code).name) + "|" + item.file + "|" + item.d.message; }

}  // namespace

int run_lint(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  std::vector<std::string> paths = a.plain.empty() ? std::vector<std::string>{"."} : a.plain;
  LintLevels levels;
  levels.deny = code_list(a.opt("deny"));
  levels.allow = code_list(a.opt("allow"));
  for (const std::set<std::string>* list : {&levels.deny, &levels.allow}) {
    for (const std::string& code : *list) {
      bool known = code == "all";
      for (const CatalogEntry& c : catalog()) known = known || code == c.name;
      if (!known) return usage("`" + code + "` isn't a code: run `molten codes`", a.json);
    }
  }
  std::vector<std::string> fixed;
  if (a.fix) {
    std::set<std::string> skip;
    for (int round = 0; round < 500; round += 1) {
      LintRun run;
      lint_paths(paths, levels, run);
      bool clean_before = run.checked;
      const LintItem* pick = nullptr;
      for (const LintItem& item : run.items) {
        if (code_is_lint(item.d.code) && item.blocked.empty() && (!item.edits.empty() || !item.moves.empty()) && skip.count(key_of(item)) == 0) {
          pick = &item;
          break;
        }
      }
      if (pick == nullptr) break;
      skip.insert(key_of(*pick));
      // Keep every file it touches, so a change that breaks the check goes back.
      std::map<std::string, std::string> kept;
      for (const Edit& e : pick->edits) kept.emplace(e.file, read_text(e.file));
      std::error_code ec;
      bool ok = apply_edits(pick->edits);
      std::vector<Move> done;
      for (const Move& m : pick->moves) {
        if (!fs::path(m.to).parent_path().empty()) fs::create_directories(fs::path(m.to).parent_path(), ec);
        fs::rename(m.from, m.to, ec);
        if (ec) {
          ok = false;
          break;
        }
        done.push_back(m);
        for (std::string& p : paths) {
          if (p == m.from) p = m.to;
        }
      }
      LintRun after;
      if (ok) lint_paths(paths, levels, after);
      if (!ok || (clean_before && !after.checked)) {
        for (const auto& [file, text] : kept) std::ofstream(file, std::ios::binary) << text;
        for (auto m = done.rbegin(); m != done.rend(); ++m) {
          fs::rename(m->to, m->from, ec);
          for (std::string& p : paths) {
            if (p == m->to) p = m->from;
          }
        }
        continue;
      }
      fixed.push_back(std::string(catalog_entry(pick->d.code).name) + " " + pick->file + ": " + pick->d.message);
      for (const auto& [file, text] : kept) activity_touch(file);
      for (const Move& m : done) activity_touch(m.to);
    }
  }
  LintRun run;
  lint_paths(paths, levels, run);
  bool ok = std::none_of(run.items.begin(), run.items.end(), [](const LintItem& i) { return i.error; });
  if (a.json) {
    // checked: the project checked clean, so the code rules ran too, not only naming and layout.
    std::string out = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"checked\":" + (run.checked ? "true" : "false");
    if (!run.unchecked.empty()) out += ",\"unchecked\":" + json_string(run.unchecked);
    out += ",\"diagnostics\":[";
    for (size_t i = 0; i < run.items.size(); i += 1) out += (i > 0 ? ",\n" : "\n") + lint_item_json(run.items[i]);
    out += "]";
    if (a.fix) {
      out += ",\"fixed\":[";
      for (size_t i = 0; i < fixed.size(); i += 1) out += (i > 0 ? "," : "") + json_string(fixed[i]);
      out += "]";
    }
    std::fputs((out + "}\n").c_str(), stdout);
  } else {
    for (const std::string& f : fixed) std::printf("fixed %s\n", f.c_str());
    for (const LintItem& item : run.items) print_item(item);
    // Errors only in a module the project uses: its own files are fine, but the code rules need a clean check.
    if (!run.unchecked.empty()) std::printf("note: the code rules (MOL0720-0722) didn't run: a module this project uses doesn't check: %s\n", run.unchecked.c_str());
    if (run.items.empty()) std::puts(run.unchecked.empty() ? "no problems" : "no problems in the project's own files");
  }
  return ok ? 0 : 1;
}

}  // namespace molten
