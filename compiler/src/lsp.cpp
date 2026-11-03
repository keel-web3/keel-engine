// molten lsp: the language server, over stdio, on the compiler's own parser, checker, formatter and lint.
// LSP 3.17 messages with Content-Length framing. Open buffers stand in for files on disk, so what an editor
// shows is what the checker reads. Ranges come from the AST's spans: 1-based byte columns there, 0-based
// UTF-16 columns here.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "format.hpp"
#include "json.hpp"
#include "json_read.hpp"
#include "lint.hpp"
#include "weights.hpp"
#include "parser.hpp"
#include "project.hpp"
#include "project_file.hpp"
#include "tools.hpp"

namespace molten {

namespace {

namespace fs = std::filesystem;

// --- Paths and URIs. ---

std::string normal(const std::string& path) {
  std::error_code ec;
  return fs::absolute(path, ec).lexically_normal().string();
}

int hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::string uri_to_path(const std::string& uri) {
  std::string s = uri.rfind("file://", 0) == 0 ? uri.substr(7) : uri;
  std::string out;
  for (size_t i = 0; i < s.size(); i += 1) {
    if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
      out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
      i += 2;
    } else {
      out += s[i];
    }
  }
  return normal(out);
}

std::string path_to_uri(const std::string& path) {
  static const char* digits = "0123456789ABCDEF";
  std::string out = "file://";
  for (unsigned char c : normal(path)) {
    if (std::isalnum(c) || std::strchr("/-._~", c) != nullptr) {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += digits[c >> 4];
      out += digits[c & 15];
    }
  }
  return out;
}

// --- Positions: 1-based byte columns in, 0-based UTF-16 out, and back. ---

std::string line_of(const std::string& text, int line) {
  size_t at = 0;
  for (int i = 1; i < line && at != std::string::npos; i += 1) {
    at = text.find('\n', at);
    if (at != std::string::npos) at += 1;
  }
  if (at == std::string::npos || at > text.size()) return "";
  size_t end = text.find('\n', at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

int utf16_of(const std::string& line, int byte_col) {
  int units = 0;
  size_t limit = std::min(line.size(), static_cast<size_t>(std::max(byte_col - 1, 0)));
  for (size_t i = 0; i < limit;) {
    unsigned char c = static_cast<unsigned char>(line[i]);
    size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    units += n == 4 ? 2 : 1;
    i += n;
  }
  return units;
}

int byte_of(const std::string& line, int utf16) {
  int units = 0;
  size_t i = 0;
  while (i < line.size() && units < utf16) {
    unsigned char c = static_cast<unsigned char>(line[i]);
    size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    units += n == 4 ? 2 : 1;
    i += n;
  }
  return static_cast<int>(i) + 1;
}

std::string position(const std::string& text, int line, int col) {
  return "{\"line\":" + std::to_string(std::max(line - 1, 0)) + ",\"character\":" + std::to_string(utf16_of(line_of(text, line), col)) + "}";
}

std::string range(const std::string& text, const Span& s) { return "{\"start\":" + position(text, s.line, s.col) + ",\"end\":" + position(text, s.end_line, s.end_col) + "}"; }

std::string whole_range(const std::string& text) {
  int lines = 1;
  for (char c : text) lines += c == '\n';
  std::string last = line_of(text, lines);
  return "{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":" + std::to_string(lines - 1) + ",\"character\":" + std::to_string(utf16_of(last, static_cast<int>(last.size()) + 1)) + "}}";
}

bool inside(const Span& s, int line, int col) {
  if (line < s.line || line > s.end_line) return false;
  if (line == s.line && col < s.col) return false;
  if (line == s.end_line && col > s.end_col) return false;
  return true;
}

// --- The server. ---

class Server {
 public:
  int run() {
    std::string body;
    while (read(body)) {
      JsonValue msg;
      if (!parse_json(body, msg)) continue;
      handle(msg);
      if (exit_) break;
    }
    return shutdown_ ? 0 : 1;
  }

 private:
  bool read(std::string& body) {
    long length = -1;
    std::string line;
    while (true) {
      line.clear();
      int c;
      while ((c = std::fgetc(stdin)) != EOF && c != '\n') line += static_cast<char>(c);
      if (c == EOF) return false;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.empty()) break;
      if (line.rfind("Content-Length:", 0) == 0) length = std::atol(line.c_str() + 15);
    }
    if (length < 0) return false;
    body.assign(static_cast<size_t>(length), '\0');
    return std::fread(body.data(), 1, body.size(), stdin) == body.size();
  }

  void send(const std::string& json) {
    std::fprintf(stdout, "Content-Length: %zu\r\n\r\n%s", json.size(), json.c_str());
    std::fflush(stdout);
  }

  static std::string id_of(const JsonValue& msg) {
    const JsonValue* id = msg.find("id");
    if (id == nullptr) return "null";
    return id->kind == JsonValue::Str ? json_string(id->text) : id->text;
  }

  void reply(const JsonValue& msg, const std::string& result) { send("{\"jsonrpc\":\"2.0\",\"id\":" + id_of(msg) + ",\"result\":" + result + "}"); }
  void fail(const JsonValue& msg, int code, const std::string& message) {
    send("{\"jsonrpc\":\"2.0\",\"id\":" + id_of(msg) + ",\"error\":{\"code\":" + std::to_string(code) + ",\"message\":" + json_string(message) + "}}");
  }
  void notify(const std::string& method, const std::string& params) { send("{\"jsonrpc\":\"2.0\",\"method\":" + json_string(method) + ",\"params\":" + params + "}"); }

  void handle(const JsonValue& msg) {
    std::string method = msg.str("method");
    const JsonValue* params = msg.find("params");
    static const JsonValue none;
    const JsonValue& p = params != nullptr ? *params : none;
    bool request = msg.find("id") != nullptr;
    if (method == "initialize") {
      initialize(p);
      return reply(msg, capabilities());
    }
    if (method == "shutdown") {
      shutdown_ = true;
      return reply(msg, "null");
    }
    if (method == "exit") {
      exit_ = true;
      return;
    }
    if (method == "textDocument/didOpen" || method == "textDocument/didChange") return changed(p, method == "textDocument/didOpen");
    if (method == "textDocument/didClose") return closed(p);
    if (method == "textDocument/didSave") return publish(doc_path(p));
    if (!request) return;
    if (shutdown_) return fail(msg, -32600, "the server is shutting down");
    if (method == "textDocument/formatting") return reply(msg, formatting(p));
    if (method == "textDocument/definition") return reply(msg, definition(p));
    if (method == "textDocument/references") return reply(msg, references(p));
    if (method == "textDocument/prepareRename") {
      std::string why;
      std::string r = prepare_rename(p, why);
      return why.empty() ? reply(msg, r) : fail(msg, -32803, why);
    }
    if (method == "textDocument/rename") {
      std::string why;
      std::string r = rename(p, why);
      return why.empty() ? reply(msg, r) : fail(msg, -32803, why);
    }
    if (method == "textDocument/hover") return reply(msg, hover(p));
    if (method == "textDocument/documentSymbol") return reply(msg, symbols(p));
    if (method == "textDocument/completion") return reply(msg, completion(p));
    if (method == "textDocument/codeAction") return reply(msg, code_actions(p));
    fail(msg, -32601, "molten lsp has no " + method);
  }

  // initializationOptions.modulePaths: the editor's module folders, for a project with no molten.json paths. A
  // relative one is from the workspace's root. ${NAME} is expanded as molten.json's are.
  static void initialize(const JsonValue& p) {
    const JsonValue* options = p.find("initializationOptions");
    const JsonValue* list = options != nullptr && options->kind == JsonValue::Obj ? options->find("modulePaths") : nullptr;
    if (list == nullptr || list->kind != JsonValue::Arr) return;
    std::string root = p.find("rootUri") != nullptr && p.find("rootUri")->kind == JsonValue::Str ? uri_to_path(p.str("rootUri")) : "";
    std::vector<std::string> folders;
    for (const JsonValue& item : list->items) {
      if (item.kind != JsonValue::Str || item.text.empty()) continue;
      std::string why;
      std::string dir = expand_vars(item.text, why);
      if (!why.empty()) {
        std::fprintf(stderr, "molten lsp: module path `%s` %s\n", item.text.c_str(), why.c_str());
        continue;
      }
      if (!fs::path(dir).is_absolute() && !root.empty()) dir = (fs::path(root) / dir).lexically_normal().string();
      folders.push_back(dir);
    }
    set_fallback_module_paths(folders);
  }

  static std::string capabilities() {
    return "{\"capabilities\":{\"positionEncoding\":\"utf-16\",\"textDocumentSync\":{\"openClose\":true,\"change\":1,\"save\":{\"includeText\":false}},"
           "\"documentFormattingProvider\":true,\"definitionProvider\":true,\"referencesProvider\":true,\"renameProvider\":{\"prepareProvider\":true},"
           "\"hoverProvider\":true,\"documentSymbolProvider\":true,\"completionProvider\":{\"triggerCharacters\":[\".\"]},"
           "\"codeActionProvider\":{\"codeActionKinds\":[\"quickfix\"]}},\"serverInfo\":{\"name\":\"molten\"}}";
  }

  // --- Documents. ---

  static std::string doc_path(const JsonValue& p) {
    const JsonValue* doc = p.find("textDocument");
    return doc == nullptr ? "" : uri_to_path(doc->str("uri"));
  }

  void changed(const JsonValue& p, bool open) {
    std::string path = doc_path(p);
    const JsonValue* doc = p.find("textDocument");
    if (path.empty() || doc == nullptr) return;
    if (open) {
      texts_[path] = doc->str("text");
    } else if (const JsonValue* changes = p.find("contentChanges"); changes != nullptr && !changes->items.empty()) {
      texts_[path] = changes->items.back().str("text");  // Full sync: the last change is the whole text.
    }
    publish(path);
  }

  void closed(const JsonValue& p) {
    std::string path = doc_path(p);
    texts_.erase(path);
    notify("textDocument/publishDiagnostics", "{\"uri\":" + json_string(path_to_uri(path)) + ",\"diagnostics\":[]}");
  }

  std::string text_of(const std::string& path) const {
    auto it = texts_.find(normal(path));
    if (it != texts_.end()) return it->second;
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
  }

  // A file's project: the root molten.json names, or the file's folder.
  static std::string scope_of(const std::string& path) {
    ProjectFile pf = find_project_file(path);
    if (pf.found && pf.error.empty()) return pf.root;
    return fs::path(path).parent_path().string();
  }

  // The project around one file, with open buffers standing in, checked.
  struct Loaded {
    Project project;
    int file = -1;
  };
  void load(const std::string& path, bool whole, Loaded& out) {
    set_source_overlay(&texts_);
    std::vector<std::string> paths = whole ? expand_paths({scope_of(path)}) : std::vector<std::string>{path};
    if (whole) {
      ProjectFile pf = find_project_file(path);
      paths.erase(std::remove_if(paths.begin(), paths.end(), [&](const std::string& f) { return from_module_path(pf, f); }), paths.end());
    }
    if (std::find_if(paths.begin(), paths.end(), [&](const std::string& f) { return normal(f) == path; }) == paths.end()) paths.push_back(path);
    Diagnostics quiet;
    if (load_project(paths, out.project, quiet)) check_project(out.project, quiet);
    set_source_overlay(nullptr);
    for (size_t i = 0; i < out.project.files.size(); i += 1) {
      if (normal(out.project.files[i].path) == path) out.file = static_cast<int>(i);
    }
  }

  // --- Diagnostics and quick fixes. ---

  void publish(const std::string& path) {
    if (path.empty()) return;
    set_source_overlay(&texts_);
    LintRun run;
    lint_paths({path}, LintLevels{}, run);
    set_source_overlay(nullptr);
    std::string text = text_of(path);
    std::string out = "[";
    bool first = true;
    for (const LintItem& item : run.items) {
      bool here = item.d.span.file >= 0 && normal(item.file) == path;
      if (!here && item.d.span.file >= 0) continue;
      const CatalogEntry& c = catalog_entry(item.d.code);
      Span span = here ? item.d.span : Span{};
      std::string data = "{\"why\":" + json_string(c.why) + ",\"fix\":" + json_string(c.fix);
      if (item.blocked.empty() && (!item.edits.empty() || !item.moves.empty())) {
        data += ",\"edits\":[";
        for (size_t i = 0; i < item.edits.size(); i += 1) {
          const Edit& e = item.edits[i];
          data += std::string(i > 0 ? "," : "") + "{\"file\":" + json_string(normal(e.file)) + ",\"line\":" + std::to_string(e.span.line) + ",\"col\":" + std::to_string(e.span.col) +
                  ",\"endLine\":" + std::to_string(e.span.end_line) + ",\"endCol\":" + std::to_string(e.span.end_col) + ",\"text\":" + json_string(e.text) + "}";
        }
        data += "],\"moves\":[";
        for (size_t i = 0; i < item.moves.size(); i += 1) data += std::string(i > 0 ? "," : "") + "{\"from\":" + json_string(normal(item.moves[i].from)) + ",\"to\":" + json_string(normal(item.moves[i].to)) + "}";
        data += "]";
      } else if (!item.blocked.empty()) {
        data += ",\"blocked\":" + json_string(item.blocked);
      }
      data += "}";
      out += std::string(first ? "" : ",") + "{\"range\":" + range(text, span) + ",\"severity\":" + (item.error ? "1" : "2") + ",\"code\":" + json_string(c.name) +
             ",\"source\":\"molten\",\"message\":" + json_string(item.d.message + (here ? "" : " (" + item.file + ")")) + ",\"data\":" + data + "}";
      first = false;
    }
    notify("textDocument/publishDiagnostics", "{\"uri\":" + json_string(path_to_uri(path)) + ",\"diagnostics\":" + out + "]}");
  }

  std::string code_actions(const JsonValue& p) {
    const JsonValue* context = p.find("context");
    const JsonValue* diags = context == nullptr ? nullptr : context->find("diagnostics");
    std::string out = "[";
    bool first = true;
    if (diags == nullptr) return "[]";
    for (const JsonValue& d : diags->items) {
      const JsonValue* data = d.find("data");
      const JsonValue* edits = data == nullptr ? nullptr : data->find("edits");
      const JsonValue* moves = data == nullptr ? nullptr : data->find("moves");
      if (edits == nullptr && moves == nullptr) continue;
      std::map<std::string, std::string> by_file;
      std::string title;
      for (const JsonValue& e : edits != nullptr ? edits->items : std::vector<JsonValue>{}) {
        std::string file = e.str("file");
        std::string text = text_of(file);
        Span s{0, static_cast<int>(e.num("line")), static_cast<int>(e.num("col")), static_cast<int>(e.num("endLine")), static_cast<int>(e.num("endCol"))};
        std::string& list = by_file[file];
        list += std::string(list.empty() ? "" : ",") + "{\"range\":" + range(text, s) + ",\"newText\":" + json_string(e.str("text")) + "}";
        if (title.empty()) title = e.str("text").empty() ? "Remove it" : "Rename to `" + e.str("text") + "`";
      }
      std::string changes = "[";
      bool any = false;
      for (const auto& [file, list] : by_file) {
        changes += std::string(any ? "," : "") + "{\"textDocument\":{\"uri\":" + json_string(path_to_uri(file)) + ",\"version\":null},\"edits\":[" + list + "]}";
        any = true;
      }
      for (const JsonValue& m : moves != nullptr ? moves->items : std::vector<JsonValue>{}) {
        changes += std::string(any ? "," : "") + "{\"kind\":\"rename\",\"oldUri\":" + json_string(path_to_uri(m.str("from"))) + ",\"newUri\":" + json_string(path_to_uri(m.str("to"))) + "}";
        if (title.empty()) title = "Move to " + fs::path(m.str("to")).filename().string();
        any = true;
      }
      if (!any) continue;
      out += std::string(first ? "" : ",") + "{\"title\":" + json_string(title + " (" + d.str("code") + ")") + ",\"kind\":\"quickfix\",\"diagnostics\":[" + write_json(d) +
             "],\"isPreferred\":true,\"edit\":{\"documentChanges\":" + changes + "]}}";
      first = false;
    }
    return out + "]";
  }

  // --- Format. ---

  std::string formatting(const JsonValue& p) {
    std::string path = doc_path(p);
    std::string text = text_of(path);
    Diagnostics quiet;
    auto module = parse_module(text, 0, quiet);
    if (!module) return "[]";  // The diagnostics already say why.
    std::string out = format_module(*module);
    if (out == text) return "[]";
    return "[{\"range\":" + whole_range(text) + ",\"newText\":" + json_string(out) + "}]";
  }

  // --- What's under the cursor. ---

  struct At {
    bool found = false;
    std::string word;
    Span span;
  };

  At word_at(const Loaded& l, const std::vector<std::vector<NameWord>>& words, const JsonValue& p) const {
    At at;
    if (l.file < 0) return at;
    const JsonValue* pos = p.find("position");
    if (pos == nullptr) return at;
    int line = static_cast<int>(pos->num("line")) + 1;
    int col = byte_of(line_of(l.project.files[static_cast<size_t>(l.file)].text, line), static_cast<int>(pos->num("character")));
    for (const NameWord& w : words[static_cast<size_t>(l.file)]) {
      if (w.span.line == line && col >= w.span.col && col <= w.span.end_col) {
        at.found = true;
        at.word = w.text;
        at.span = w.span;
        return at;
      }
    }
    return at;
  }

  // The smallest named expression at a spot that the checker resolved.
  struct Found {
    const Expr* expr = nullptr;
    int size = 1 << 30;
  };
  static void deepest(const Expr* e, const At& at, Found& f) {
    if (e == nullptr) return;
    bool names = (e->kind == EK::Name || e->kind == EK::Field || e->kind == EK::Call) && inside(e->span, at.span.line, at.span.col);
    if (names) {
      const Expr* named = e->kind == EK::Call && !e->kids.empty() ? e->kids[0].get() : e;
      bool same = named->text == at.word || (named->kind == EK::Name && named->text == at.word);
      int size = (e->span.end_line - e->span.line) * 1000 + (e->span.end_col - e->span.col);
      if (same && size < f.size) {
        f.expr = named;
        f.size = size;
      }
    }
    for (const ExprP& k : e->kids) deepest(k.get(), at, f);
    for (const ExprP& k : e->parts) deepest(k.get(), at, f);
  }
  static void deepest(const Block& b, const At& at, Found& f) {
    for (const StmtP& s : b.stmts) {
      deepest(s->a.get(), at, f);
      deepest(s->b.get(), at, f);
      for (const FieldInit& fi : s->fields) deepest(fi.value.get(), at, f);
      deepest(s->then_block, at, f);
      deepest(s->else_block, at, f);
    }
  }
  static void deepest(const Decl& d, const At& at, Found& f) {
    for (const Expr* e : {d.value.get(), d.cond.get(), d.every.get(), d.at.get(), d.else_value.get(), d.key.get(), d.off.get(), d.target.get()}) deepest(e, at, f);
    for (const Param& p : d.params) {
      deepest(p.low.get(), at, f);
      deepest(p.high.get(), at, f);
      deepest(p.fallback.get(), at, f);
    }
    deepest(d.body, at, f);
    for (const DeclP& m : d.members) deepest(*m, at, f);
  }

  struct Target {
    std::vector<std::pair<int, Span>> places;  // Where it's declared.
    const Decl* decl = nullptr;
    const Expr* expr = nullptr;
  };

  Target resolve(const Loaded& l, const std::vector<NameSite>& sites, const At& at) const {
    Target t;
    if (!at.found) return t;
    // On a declaration's own name.
    for (const NameSite& s : sites) {
      if (s.file == l.file && s.at.line == at.span.line && s.at.col == at.span.col) {
        t.places.emplace_back(s.file, s.at);
        t.decl = s.decl;
        return t;
      }
    }
    // A `use` line: the module's file.
    const Module* here = nullptr;
    for (const auto& m : l.project.modules) {
      if (m->file == l.file) here = m.get();
    }
    if (here != nullptr) {
      for (const DeclP& d : here->decls) {
        if (d->kind != DK::Use || d->span.line != at.span.line) continue;
        for (const auto& m : l.project.modules) {
          if (m->name != d->name) continue;
          for (const DeclP& line : m->decls) {
            if (line->kind == DK::Module) t.places.emplace_back(m->file, line->span);
          }
        }
        return t;
      }
      Found f;
      for (const DeclP& d : here->decls) deepest(*d, at, f);
      t.expr = f.expr;
      if (f.expr != nullptr && f.expr->decl != nullptr) {
        t.decl = f.expr->decl;
        for (const NameSite& s : sites) {
          if (s.decl == t.decl) t.places.emplace_back(s.file, s.at);
        }
        if (t.places.empty()) t.places.emplace_back(t.decl->span.file, t.decl->span);
        return t;
      }
      if (f.expr != nullptr && (f.expr->ref == Ref::Local || f.expr->ref == Ref::Param)) {
        // The nearest declaration of that name above it in this file.
        const NameSite* best = nullptr;
        for (const NameSite& s : sites) {
          if (s.file == l.file && s.name == at.word && (s.at.line < at.span.line || (s.at.line == at.span.line && s.at.col < at.span.col))) best = &s;
        }
        if (best != nullptr) t.places.emplace_back(best->file, best->at);
        return t;
      }
    }
    // By name: this file's first, then anywhere.
    for (const NameSite& s : sites) {
      if (s.name == at.word && s.file == l.file) t.places.emplace_back(s.file, s.at);
    }
    if (t.places.empty()) {
      for (const NameSite& s : sites) {
        if (s.name == at.word) t.places.emplace_back(s.file, s.at);
      }
    }
    if (t.places.size() == 1) {
      for (const NameSite& s : sites) {
        if (s.file == t.places[0].first && s.at.line == t.places[0].second.line && s.at.col == t.places[0].second.col) t.decl = s.decl;
      }
    }
    return t;
  }

  std::string location(const Loaded& l, int file, const Span& span) const {
    if (file < 0 || static_cast<size_t>(file) >= l.project.files.size()) return "";
    const SourceFile& f = l.project.files[static_cast<size_t>(file)];
    return "{\"uri\":" + json_string(path_to_uri(f.path)) + ",\"range\":" + range(f.text, span) + "}";
  }

  std::string definition(const JsonValue& p) {
    Loaded l;
    std::string path = doc_path(p);
    load(path, true, l);
    auto words = project_words(l.project);
    auto sites = project_sites(l.project);
    Target t = resolve(l, sites, word_at(l, words, p));
    std::string out = "[";
    for (size_t i = 0; i < t.places.size(); i += 1) out += (i > 0 ? "," : "") + location(l, t.places[i].first, t.places[i].second);
    return out + "]";
  }

  std::string references(const JsonValue& p) {
    Loaded l;
    load(doc_path(p), true, l);
    auto words = project_words(l.project);
    auto sites = project_sites(l.project);
    At at = word_at(l, words, p);
    if (!at.found) return "[]";
    int declared = 0;
    for (const NameSite& s : sites) declared += s.name == at.word;
    std::vector<std::pair<int, Span>> found;
    if (declared == 1) {
      // One thing has this name, so every use of the word is it: the same rule rename uses.
      for (size_t f = 0; f < words.size(); f += 1) {
        for (const NameWord& w : words[f]) {
          if (w.text == at.word) found.emplace_back(static_cast<int>(f), w.span);
        }
      }
    } else {
      Target t = resolve(l, sites, at);
      found = t.places;
      if (t.decl != nullptr) {
        std::function<void(const Expr*)> walk = [&](const Expr* e) {
          if (e == nullptr) return;
          if (e->decl == t.decl && (e->kind == EK::Name || e->kind == EK::Field)) {
            Span s = e->span;
            if (e->kind == EK::Field) s.col = s.end_col - static_cast<int>(e->text.size());
            found.emplace_back(s.file, s);
          }
          for (const ExprP& k : e->kids) walk(k.get());
          for (const ExprP& k : e->parts) walk(k.get());
        };
        std::function<void(const Block&)> block = [&](const Block& b) {
          for (const StmtP& s : b.stmts) {
            walk(s->a.get());
            walk(s->b.get());
            for (const FieldInit& fi : s->fields) walk(fi.value.get());
            block(s->then_block);
            block(s->else_block);
          }
        };
        std::function<void(const Decl&)> decl = [&](const Decl& d) {
          for (const Expr* e : {d.value.get(), d.cond.get(), d.every.get(), d.at.get(), d.else_value.get(), d.key.get(), d.off.get(), d.target.get()}) walk(e);
          block(d.body);
          for (const DeclP& m : d.members) decl(*m);
        };
        for (const auto& m : l.project.modules) {
          for (const DeclP& d : m->decls) decl(*d);
        }
      }
    }
    std::string out = "[";
    for (size_t i = 0; i < found.size(); i += 1) out += (i > 0 ? "," : "") + location(l, found[i].first, found[i].second);
    return out + "]";
  }

  std::string prepare_rename(const JsonValue& p, std::string& why) {
    Loaded l;
    load(doc_path(p), true, l);
    auto words = project_words(l.project);
    At at = word_at(l, words, p);
    if (!at.found) {
      why = "there's no name here";
      return "null";
    }
    RenamePlan plan = plan_rename(l.project, at.word, "molten_rename_probe_7f3a");
    if (!plan.blocked.empty()) {
      why = plan.blocked;
      return "null";
    }
    const std::string& text = l.project.files[static_cast<size_t>(l.file)].text;
    return "{\"range\":" + range(text, at.span) + ",\"placeholder\":" + json_string(at.word) + "}";
  }

  std::string rename(const JsonValue& p, std::string& why) {
    Loaded l;
    load(doc_path(p), true, l);
    auto words = project_words(l.project);
    At at = word_at(l, words, p);
    if (!at.found) {
      why = "there's no name here";
      return "null";
    }
    RenamePlan plan = plan_rename(l.project, at.word, p.str("newName"));
    if (!plan.blocked.empty()) {
      why = plan.blocked;
      return "null";
    }
    std::map<std::string, std::string> by_file;
    for (const Edit& e : plan.edits) {
      std::string& list = by_file[e.file];
      list += std::string(list.empty() ? "" : ",") + "{\"range\":" + range(text_of(e.file), e.span) + ",\"newText\":" + json_string(e.text) + "}";
    }
    std::string out = "{\"changes\":{";
    bool first = true;
    for (const auto& [file, list] : by_file) {
      out += std::string(first ? "" : ",") + json_string(path_to_uri(file)) + ":[" + list + "]";
      first = false;
    }
    return out + "}}";
  }

  std::string hover(const JsonValue& p) {
    Loaded l;
    load(doc_path(p), true, l);
    auto words = project_words(l.project);
    auto sites = project_sites(l.project);
    At at = word_at(l, words, p);
    Target t = resolve(l, sites, at);
    std::string body;
    if (t.decl != nullptr) {
      body = format_header(*t.decl);
      if (t.decl->vtype != nullptr && !t.decl->type && t.decl->kind != DK::Fn) body += "\n// " + t.decl->name + ": " + t.decl->vtype->name;
      // Its level, as a type is shown: its own word, or what it takes from its group, its parent or the default.
      if (weighs(t.decl->kind)) {
        Weights w(l.project);
        Weights::Of of = w.of(*t.decl);
        body += "\n// level: " + weight_label(of.weight) + (of.need ? ", need" : "") + (of.from == "its own word" ? "" : " (" + of.from + ")");
      }
      std::string notes;
      for (const Comment& c : t.decl->leading) notes += c.text.substr(c.text.rfind("//", 0) == 0 ? 2 : 0) + "\n";
      body = "```molten\n" + body + "\n```" + (notes.empty() ? "" : "\n" + notes);
    } else if (t.expr != nullptr && t.expr->type != nullptr) {
      body = "```molten\n" + at.word + ": " + t.expr->type->name + "\n```";
    } else {
      return "null";
    }
    const std::string& text = l.project.files[static_cast<size_t>(l.file)].text;
    return "{\"contents\":{\"kind\":\"markdown\",\"value\":" + json_string(body) + "},\"range\":" + range(text, at.span) + "}";
  }

  // --- Outline. ---

  static int symbol_kind(DK k) {
    switch (k) {
      case DK::Kind: return 5;
      case DK::TypeStruct: return 23;
      case DK::TypeEnum: return 10;
      case DK::Face: return 11;
      case DK::Fn: case DK::Recipe: case DK::Anim: return 12;
      case DK::Event: return 24;
      case DK::Const: return 14;
      case DK::Var: case DK::In: case DK::Key: case DK::FaceField: return 8;
      case DK::Let: case DK::Art: case DK::Level: case DK::Part: return 7;
      case DK::Rule: case DK::On: case DK::Action: case DK::Home: case DK::Item: return 6;
      case DK::State: case DK::Screen: case DK::Space: return 19;
      case DK::Target: return 3;
      default: return 13;
    }
  }

  std::string symbol_list(const std::vector<DeclP>& decls, const std::string& text, int last_line) const {
    std::string out = "[";
    bool first = true;
    for (size_t i = 0; i < decls.size(); i += 1) {
      const Decl& d = *decls[i];
      if (d.kind == DK::Use || d.kind == DK::Module || d.kind == DK::Tier || d.name.empty()) continue;
      int end = last_line;
      for (size_t j = i + 1; j < decls.size(); j += 1) {
        int next = decls[j]->leading.empty() ? decls[j]->span.line : decls[j]->leading.front().line;
        end = std::max(d.span.end_line, next - 1);
        break;
      }
      Span whole{0, d.span.line, 1, end, static_cast<int>(line_of(text, end).size()) + 1};
      Span name = d.span;
      std::string label = d.kind == DK::Target ? "target " + d.name : d.name;
      out += std::string(first ? "" : ",") + "{\"name\":" + json_string(label) + ",\"detail\":" + json_string(format_header(d)) + ",\"kind\":" + std::to_string(symbol_kind(d.kind)) +
             ",\"range\":" + range(text, whole) + ",\"selectionRange\":" + range(text, name);
      if (!d.members.empty()) out += ",\"children\":" + symbol_list(d.members, text, end);
      out += "}";
      first = false;
    }
    return out + "]";
  }

  std::string symbols(const JsonValue& p) {
    std::string path = doc_path(p);
    std::string text = text_of(path);
    Diagnostics quiet;
    auto module = parse_module(text, 0, quiet);
    if (!module) return "[]";
    int lines = 1;
    for (char c : text) lines += c == '\n';
    return symbol_list(module->decls, text, lines);
  }

  // --- Completion: names in scope, members after a module's name, and the language's words. ---

  std::string completion(const JsonValue& p) {
    std::string path = doc_path(p);
    Loaded l;
    load(path, false, l);
    if (l.file < 0) return "[]";
    const JsonValue* pos = p.find("position");
    int line = pos == nullptr ? 1 : static_cast<int>(pos->num("line")) + 1;
    std::string text_line = line_of(l.project.files[static_cast<size_t>(l.file)].text, line);
    int col = byte_of(text_line, pos == nullptr ? 0 : static_cast<int>(pos->num("character")));
    size_t start = static_cast<size_t>(std::max(col - 1, 0));
    while (start > 0 && (std::isalnum(static_cast<unsigned char>(text_line[start - 1])) || text_line[start - 1] == '_')) start -= 1;
    std::string qualifier;
    if (start > 0 && text_line[start - 1] == '.') {
      size_t q = start - 1;
      while (q > 0 && (std::isalnum(static_cast<unsigned char>(text_line[q - 1])) || text_line[q - 1] == '_')) q -= 1;
      qualifier = text_line.substr(q, start - 1 - q);
    }
    std::vector<std::pair<std::string, int>> items;  // label, CompletionItemKind
    auto add_decls = [&](const std::vector<DeclP>& decls) {
      for (const DeclP& d : decls) {
        if (d->name.empty() || d->kind == DK::Use || d->kind == DK::Module || d->kind == DK::Target) continue;
        int kind = d->kind == DK::Fn || d->kind == DK::Recipe ? 3 : d->kind == DK::Const ? 21 : d->kind == DK::Kind || d->kind == DK::TypeStruct ? 7 : d->kind == DK::TypeEnum ? 13 : d->kind == DK::Event ? 23 : 6;
        items.emplace_back(d->name, kind);
        if (d->kind == DK::TypeEnum) {
          for (const std::string& n : d->names) items.emplace_back(n, 20);
        }
      }
    };
    const Module* here = nullptr;
    for (const auto& m : l.project.modules) {
      if (m->file == l.file) here = m.get();
    }
    if (!qualifier.empty()) {
      for (const auto& m : l.project.modules) {
        if (m->short_name == qualifier) add_decls(m->decls);
      }
    } else if (here != nullptr) {
      add_decls(here->decls);
      for (const DeclP& d : here->decls) {
        // Members of the block the cursor is in.
        if (!d->members.empty() && d->span.line <= line) {
          int next = 1 << 30;
          for (const DeclP& o : here->decls) {
            if (o->span.line > d->span.line) next = std::min(next, o->span.line);
          }
          if (line < next) add_decls(d->members);
        }
        if (d->kind == DK::Use) {
          for (const auto& m : l.project.modules) {
            if (m->name == d->name) items.emplace_back(m->short_name, 9);
          }
        }
      }
      for (const char* w : {"let", "var", "if", "else", "for", "return", "send", "spawn", "end", "when", "every", "rule", "on", "kind", "fn", "const", "type", "event", "use",
                            "true", "false", "none", "self", "tick", "input", "and", "or", "u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64", "q4", "q8", "num",
                            "bool", "text", "wrap", "clamp", "trunc", "floor", "ceil", "round", "near"}) {
        items.emplace_back(w, 14);
      }
      // The level words, only where a declaration starts: nothing but spaces before them on the line.
      if (text_line.find_first_not_of(" \t") >= start) {
        for (const char* w : {"core", "faithful", "close", "loose", "extra", "need"}) items.emplace_back(w, 14);
      }
      // A game that isn't deterministic has a clock and real randomness for its rules.
      if (!l.project.determinism.value) {
        items.emplace_back("now", 14);
        items.emplace_back("entropy", 3);
      }
    }
    std::set<std::string> seen;
    std::string out = "[";
    bool first = true;
    for (const auto& [label, kind] : items) {
      if (!seen.insert(label).second) continue;
      out += std::string(first ? "" : ",") + "{\"label\":" + json_string(label) + ",\"kind\":" + std::to_string(kind) + "}";
      first = false;
    }
    return out + "]";
  }

  std::map<std::string, std::string> texts_;  // Open buffers, by absolute path.
  bool shutdown_ = false;
  bool exit_ = false;
};

}  // namespace

int run_lsp(const Args& a) {
  (void)a;
  Server server;
  return server.run();
}

}  // namespace molten
