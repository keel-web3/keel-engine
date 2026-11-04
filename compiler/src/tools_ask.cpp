// Questions about code, so an agent reads answers and not files: why, impact, explain and fit.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

#include <unistd.h>

#include "check.hpp"
#include "format.hpp"
#include "json.hpp"
#include "targets.hpp"
#include "tiles16.hpp"
#include "tools.hpp"
#include "weights.hpp"

namespace molten {

namespace fs = std::filesystem;

std::string project_path(const std::vector<std::string>& plain, size_t index) { return plain.size() > index ? plain[index] : "."; }

std::string where_of(const Project& project, const Decl& d) { return base_name(project.files[size_t(d.span.file)].path) + ":" + std::to_string(d.span.line); }

namespace {

std::vector<std::string> split_path(const std::string& path) {
  std::vector<std::string> out;
  std::string piece;
  int depth = 0;
  for (char c : path) {
    if (c == '(' || c == '[') depth += 1;
    if (c == ')' || c == ']') depth -= 1;
    if (c == '.' && depth == 0) {
      out.push_back(piece);
      piece.clear();
    } else {
      piece += c;
    }
  }
  out.push_back(piece);
  return out;
}

int rank_of(const Decl& d) {
  if (d.stub) return 0;
  switch (d.kind) {
    case DK::Kind: case DK::State: return 5;
    case DK::Recipe: case DK::TypeStruct: case DK::TypeEnum: return 4;
    case DK::Fn: case DK::Const: return 3;
    case DK::Face: case DK::Event: return 2;
    default: return 1;
  }
}

Decl* member_of(Decl& owner, const std::string& name) {
  for (DeclP& m : owner.members) {
    if (m->name == name && m->kind != DK::Join) return m.get();
  }
  return nullptr;
}

}  // namespace

bool find_path(Project& project, const std::string& path, Found& out) {
  std::vector<std::string> parts = split_path(path);
  Module* only = nullptr;
  size_t at = 0;
  size_t best = 0;
  for (auto& m : project.modules) {
    std::vector<std::string> name = split_path(m->name);
    if (name.size() >= parts.size() || name.size() <= best) continue;
    if (std::equal(name.begin(), name.end(), parts.begin())) {
      only = m.get();
      best = name.size();
    }
  }
  at = best;
  std::string head = parts[at];
  size_t bracket = head.find('[');
  if (bracket != std::string::npos) {
    out.row = std::strtoll(head.c_str() + bracket + 1, nullptr, 10);
    head = head.substr(0, bracket);
  }
  // A stub keeps its dots in its name, as trade.arrive does.
  std::string dotted = head;
  for (size_t k = at + 1; k < parts.size(); k += 1) dotted += "." + parts[k];
  Decl* best_decl = nullptr;
  Module* home = nullptr;
  for (auto& m : project.modules) {
    if (only != nullptr && m.get() != only) continue;
    if (only == nullptr && m->short_name == head && parts.size() > at + 1) {
      // `flight.step`: a module by its last word.
      for (DeclP& d : m->decls) {
        if (d->name == parts[at + 1] && (best_decl == nullptr || rank_of(*d) > rank_of(*best_decl))) {
          best_decl = d.get();
          home = m.get();
        }
      }
    }
    for (DeclP& d : m->decls) {
      if (d->kind == DK::Use || d->kind == DK::Module || d->kind == DK::Entry || d->kind == DK::Always || d->kind == DK::Target) continue;
      if (d->name == dotted && (best_decl == nullptr || rank_of(*d) > rank_of(*best_decl))) {
        best_decl = d.get();
        home = m.get();
        at = parts.size();
      }
      if (d->name == head && (best_decl == nullptr || rank_of(*d) > rank_of(*best_decl))) {
        best_decl = d.get();
        home = m.get();
      }
    }
  }
  if (best_decl == nullptr) return false;
  if (best_decl->name != dotted && best_decl->name == parts[std::min(at + 1, parts.size() - 1)] && best_decl->name != head) at += 1;
  out.module = home;
  out.decl = best_decl;
  if (at >= parts.size()) return true;
  at += 1;
  if (best_decl->kind == DK::Kind || best_decl->kind == DK::State || best_decl->kind == DK::TypeStruct || best_decl->kind == DK::Face || best_decl->kind == DK::Screen) {
    if (at < parts.size() && (parts[at] == "var" || parts[at] == "rule" || parts[at] == "let" || parts[at] == "on" || parts[at] == "art") && at + 1 < parts.size()) at += 1;
    if (at < parts.size()) {
      Decl* m = member_of(*best_decl, parts[at]);
      if (m == nullptr) return false;
      out.owner = best_decl;
      out.decl = m;
      at += 1;
    }
  }
  for (; at < parts.size(); at += 1) out.rest.push_back(parts[at]);
  return true;
}

namespace {

std::string source_line(const Project& project, const Span& span) {
  const std::string& text = project.files[size_t(span.file)].text;
  int line = 1;
  size_t from = 0;
  while (line < span.line) {
    size_t next = text.find('\n', from);
    if (next == std::string::npos) return "";
    from = next + 1;
    line += 1;
  }
  size_t to = text.find('\n', from);
  std::string out = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
  size_t start = out.find_first_not_of(' ');
  return start == std::string::npos ? "" : out.substr(start);
}

// Everything under one piece: each expression, with the statement or member it stands in.
struct Walker {
  std::function<void(Expr&)> on_expr;
  std::function<void(Stmt&)> on_stmt;
  std::function<void(Decl&, FieldInit&)> on_field;

  void expr(Expr* e) {
    if (e == nullptr) return;
    if (on_expr) on_expr(*e);
    for (ExprP& k : e->kids) expr(k.get());
    for (ExprP& p : e->parts) expr(p.get());
  }
  void block(Block& b) {
    for (StmtP& s : b.stmts) stmt(*s);
  }
  void stmt(Stmt& s) {
    if (on_stmt) on_stmt(s);
    expr(s.a.get());
    expr(s.b.get());
    block(s.then_block);
    block(s.else_block);
    for (FieldInit& f : s.fields) expr(f.value.get());
  }
  void decl(Decl& d) {
    expr(d.value.get());
    expr(d.target.get());
    expr(d.cond.get());
    expr(d.every.get());
    expr(d.at.get());
    expr(d.else_value.get());
    expr(d.key.get());
    expr(d.off.get());
    block(d.body);
    for (FieldInit& f : d.fields) {
      if (on_field) on_field(d, f);
      expr(f.value.get());
    }
  }
};

struct Site {
  std::string in, kind, at, line;
  int number = 0;
};

const char* decl_word(const Decl& d) {
  switch (d.kind) {
    case DK::Var: return "var";
    case DK::Let: return "let";
    case DK::In: return "in";
    case DK::Key: return "key";
    case DK::Art: return "art";
    case DK::Rule: return "rule";
    case DK::On: return "on";
    case DK::Join: return "join";
    case DK::Always: return "always";
    case DK::Draw: return "draw";
    case DK::Show: return "show";
    case DK::Fn: return "fn";
    case DK::Const: return "const";
    case DK::Kind: return "kind";
    case DK::State: return "state";
    case DK::Recipe: return "recipe";
    case DK::TypeStruct: return "type";
    case DK::TypeEnum: return "type";
    case DK::Face: return "face";
    case DK::FaceField: return "face field";
    case DK::Event: return "event";
    case DK::Action: return "action";
    case DK::Part: return "part";
    case DK::Level: return "level";
    case DK::Identity: return "identity";
    default: return "piece";
  }
}

// Does this expression read `target`?
bool reads(Expr& e, Decl& target, Decl* owner) {
  if (e.kind == EK::Name || e.kind == EK::Call) {
    if (e.decl == &target) return true;
  }
  if (e.kind == EK::Field) {
    if (e.decl == &target) return true;
    Expr& base = *e.kids[0];
    const Type* t = base.type;
    if (t != nullptr && t->kind == TK::Optional) t = t->elem;
    if (owner != nullptr && e.text == target.name) {
      if (t != nullptr && (t->kind == TK::Struct || t->kind == TK::Row) && t->decl == owner) return true;
      if (base.kind == EK::Name && base.text == owner->name) return true;
      if (base.kind == EK::Self && (owner->kind == DK::Kind)) return false;  // e.decl covers it.
    }
  }
  if (e.kind == EK::Name && e.ref == Ref::Member && e.decl == nullptr && owner != nullptr && owner->kind == DK::Face && e.text == target.name) return true;
  return false;
}

void each_piece(Project& project, const std::function<void(Module&, Decl&, Decl*)>& visit) {
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->kind == DK::Use || d->kind == DK::Module) continue;
      if (d->members.empty() || d->kind == DK::Fn) {
        visit(*m, *d, nullptr);
        continue;
      }
      visit(*m, *d, nullptr);
      for (DeclP& k : d->members) visit(*m, *k, d.get());
    }
  }
}

std::string piece_name(const Decl& d, Decl* owner) {
  std::string name = d.name.empty() ? std::string(decl_word(d)) : d.name;
  if (d.kind == DK::Join) name = "join " + d.name;
  if (d.kind == DK::Always) name = "always";
  if (d.kind == DK::Draw) name = "draw";
  if (d.kind == DK::Show) name = "show";
  return owner != nullptr ? owner->name + "." + name : name;
}

JsonValue sites_json(const std::vector<Site>& sites) {
  JsonValue out;
  out.kind = JsonValue::Arr;
  for (const Site& s : sites) {
    JsonValue v;
    v.set("in") = json_text(s.in);
    v.set("kind") = json_text(s.kind);
    v.set("at") = json_text(s.at);
    v.set("line") = json_text(s.line);
    out.items.push_back(v);
  }
  return out;
}

std::string type_text(const Decl& d) { return d.vtype != nullptr ? d.vtype->name : ""; }

std::vector<Site> read_sites(Project& project, Decl& target, Decl* owner, std::vector<std::pair<Decl*, Decl*>>* through) {
  std::vector<Site> out;
  std::set<std::string> seen;
  each_piece(project, [&](Module&, Decl& d, Decl* parent) {
    if (&d == &target) return;
    bool hit = false;
    Walker w;
    w.on_expr = [&](Expr& e) {
      if (!reads(e, target, owner)) return;
      hit = true;
      Site s{piece_name(d, parent), decl_word(d), base_name(project.files[size_t(e.span.file)].path) + ":" + std::to_string(e.span.line), source_line(project, e.span), e.span.line};
      if (seen.insert(s.in + s.at).second) out.push_back(s);
    };
    w.on_field = [&](Decl& holder, FieldInit& f) {
      // `join Ships { flight }`: the shorthand reads the column by its own name.
      if (holder.kind == DK::Join && !f.value && parent == owner && f.name == target.name) {
        hit = true;
        Site s{piece_name(d, parent), "join", where_of(project, holder), source_line(project, holder.span), holder.span.line};
        if (seen.insert(s.in + s.at).second) out.push_back(s);
        if (through != nullptr && holder.join_face != nullptr) {
          if (Decl* field = member_of(*holder.join_face, f.name)) through->emplace_back(field, holder.join_face);
        }
      } else if (holder.kind == DK::Join && f.value && through != nullptr && holder.join_face != nullptr) {
        Walker inner;
        bool named = false;
        inner.on_expr = [&](Expr& e) { named = named || reads(e, target, owner); };
        inner.expr(f.value.get());
        if (named) {
          if (Decl* field = member_of(*holder.join_face, f.name)) through->emplace_back(field, holder.join_face);
        }
      }
    };
    w.decl(d);
    if (hit && through != nullptr && d.kind == DK::Let) through->emplace_back(&d, parent);
  });
  return out;
}

std::vector<Site> write_sites(Project& project, Decl& target, Decl* owner) {
  std::vector<Site> out;
  if (owner == nullptr) return out;
  each_piece(project, [&](Module&, Decl& d, Decl* parent) {
    Walker w;
    w.on_stmt = [&](Stmt& s) {
      if (s.kind != SK::Assign) return;
      Expr* root = s.a.get();
      while (root->kind == EK::Field || root->kind == EK::Index || root->kind == EK::Paren) {
        if (root->kind == EK::Field && root->kids[0]->kind == EK::Name && root->kids[0]->text == owner->name && root->text == target.name) {
          out.push_back({piece_name(d, parent), decl_word(d), base_name(project.files[size_t(s.span.file)].path) + ":" + std::to_string(s.span.line), source_line(project, s.span), s.span.line});
          return;
        }
        root = root->kids[0].get();
      }
      if (root->kind == EK::Name && root->text == target.name && parent == owner) {
        out.push_back({piece_name(d, parent), decl_word(d), base_name(project.files[size_t(s.span.file)].path) + ":" + std::to_string(s.span.line), source_line(project, s.span), s.span.line});
      }
    };
    w.on_expr = [&](Expr& e) {
      if (e.kind != EK::Call) return;
      for (size_t i = 0; i < e.arg_mut.size(); i += 1) {
        if (e.arg_mut[i] && i + 1 < e.kids.size() && e.kids[i + 1]->kind == EK::Name && e.kids[i + 1]->text == target.name && parent == owner) {
          out.push_back({piece_name(d, parent), decl_word(d), base_name(project.files[size_t(e.span.file)].path) + ":" + std::to_string(e.span.line), source_line(project, e.span), e.span.line});
        }
      }
    };
    w.decl(d);
  });
  return out;
}

}  // namespace

// Everything that reads a value, before anyone edits it.
int run_impact(const Args& a) {
  if (!a.bad.empty() || a.plain.empty()) return usage("impact takes a path, as Ship.shield, and an optional file or folder", a.json);
  std::string where = project_path(a.plain, 1);
  Project project;
  Diagnostics diags;
  if (load_project({where}, project, diags)) check_project(project, diags);
  Found found;
  if (!find_path(project, a.plain[0], found) || !found.rest.empty()) return tool_error(Code::MOL0605, where, "nothing here is named `" + a.plain[0] + "`", a.json);
  Decl& target = *found.decl;
  JsonValue out;
  out.set("path") = json_text(a.plain[0]);
  out.set("kind") = json_text(decl_word(target));
  out.set("type") = json_text(type_text(target));
  out.set("declared") = json_text(where_of(project, target));
  std::vector<std::pair<Decl*, Decl*>> through;
  std::vector<Site> sites = read_sites(project, target, found.owner, &through);
  out.set("reads") = sites_json(sites);
  std::vector<Site> writes = write_sites(project, target, found.owner);
  out.set("writes") = sites_json(writes);
  // A let or a face field that reads it passes it on, so what reads those is hit too.
  JsonValue& onward = out.set("through");
  onward.kind = JsonValue::Arr;
  std::set<Decl*> done = {&target};
  for (size_t i = 0; i < through.size() && i < 64; i += 1) {
    auto [d, owner] = through[i];
    if (!done.insert(d).second) continue;
    std::vector<std::pair<Decl*, Decl*>> more;
    std::vector<Site> also = read_sites(project, *d, owner, &more);
    through.insert(through.end(), more.begin(), more.end());
    JsonValue v;
    v.set("via") = json_text((owner != nullptr ? owner->name + "." : "") + d->name);
    v.set("kind") = json_text(decl_word(*d));
    v.set("reads") = sites_json(also);
    onward.items.push_back(v);
    sites.insert(sites.end(), also.begin(), also.end());
  }
  out.set("total") = json_number(static_cast<long long>(sites.size()));
  if (a.json) {
    std::puts(write_json(out).c_str());
    return 0;
  }
  std::printf("%s: %s %s, %s\n", a.plain[0].c_str(), decl_word(target), type_text(target).c_str(), where_of(project, target).c_str());
  for (const JsonValue& s : out.find("writes")->items) std::printf("  writes %s %s: %s\n", s.str("in").c_str(), s.str("at").c_str(), s.str("line").c_str());
  for (const JsonValue& s : out.find("reads")->items) std::printf("  reads  %s %s: %s\n", s.str("in").c_str(), s.str("at").c_str(), s.str("line").c_str());
  for (const JsonValue& t : onward.items) {
    std::printf("  via %s\n", t.str("via").c_str());
    for (const JsonValue& s : t.find("reads")->items) std::printf("    reads %s %s: %s\n", s.str("in").c_str(), s.str("at").c_str(), s.str("line").c_str());
  }
  return 0;
}

namespace {

// The chain behind one value: its equation, what the equation reads, each with its real number where a run gives one.
struct WhyNode {
  std::string name, kind, equation, value, at;
  std::vector<WhyNode> reads;
  std::vector<std::string> writers, calls, consts;
};

void why_node(Project& project, Decl& d, Decl* owner, const JsonValue* row, std::set<Decl*> path, WhyNode& out) {
  out.name = d.name;
  out.kind = decl_word(d);
  out.at = where_of(project, d);
  path.insert(&d);
  if (row != nullptr) {
    const JsonValue* v = row->find(d.name);
    if (v == nullptr && row->find("lets") != nullptr) v = row->find("lets")->find(d.name);
    if (v != nullptr) out.value = write_json(*v);
  }
  if (d.kind == DK::Var || d.kind == DK::In || d.kind == DK::Key) {
    for (const Site& s : write_sites(project, d, owner)) out.writers.push_back(s.in + " " + s.at + ": " + s.line);
    // What those writers lean on: the fns they call, and each constant on the way, with its value.
    std::vector<Decl*> queue;
    std::set<Decl*> seen;
    Walker into;
    into.on_expr = [&](Expr& e) {
      if (e.decl != nullptr && (e.decl->kind == DK::Fn || e.decl->kind == DK::Const) && !e.decl->stub && seen.insert(e.decl).second) queue.push_back(e.decl);
    };
    if (owner != nullptr) {
      for (DeclP& m : owner->members) {
        if ((m->kind != DK::Rule && m->kind != DK::On) || m->aside) continue;
        bool writes = false;
        for (const Site& s : write_sites(project, d, owner)) writes = writes || s.in == owner->name + "." + m->name;
        if (writes) into.decl(*m);
      }
    }
    for (size_t i = 0; i < queue.size() && i < 256; i += 1) into.decl(*queue[i]);
    for (Decl* k : queue) {
      if (k->kind == DK::Fn) out.calls.push_back(k->name + " " + where_of(project, *k));
      else out.consts.push_back(k->name + " = " + (k->value ? format_expr(*k->value) : "?") + " " + where_of(project, *k));
    }
    if (d.kind != DK::Var) return;
  }
  if (d.value == nullptr) return;
  if (d.kind != DK::Let && d.kind != DK::Var) return;
  if (d.kind == DK::Var) out.equation = "starts as " + format_expr(*d.value);
  else out.equation = format_expr(*d.value);
  if (d.kind == DK::Var) return;
  std::vector<Decl*> names;
  Walker w;
  w.on_expr = [&](Expr& e) {
    if ((e.kind == EK::Name || e.kind == EK::Field) && e.decl != nullptr && e.ref == Ref::Member && owner != nullptr) {
      if (std::find_if(owner->members.begin(), owner->members.end(), [&](const DeclP& m) { return m.get() == e.decl; }) != owner->members.end() && std::find(names.begin(), names.end(), e.decl) == names.end()) names.push_back(e.decl);
    }
  };
  w.expr(d.value.get());
  for (Decl* read : names) {
    if (path.count(read) != 0) continue;
    WhyNode next;
    why_node(project, *read, owner, row, path, next);
    out.reads.push_back(std::move(next));
  }
}

JsonValue why_json(const WhyNode& n) {
  JsonValue v;
  v.set("name") = json_text(n.name);
  v.set("kind") = json_text(n.kind);
  v.set("at") = json_text(n.at);
  if (!n.value.empty()) {
    JsonValue parsed;
    parse_json(n.value, parsed);
    v.set("value") = parsed;
  }
  if (!n.equation.empty()) v.set("equation") = json_text(n.equation);
  if (!n.writers.empty()) {
    JsonValue& w = v.set("writtenBy");
    w.kind = JsonValue::Arr;
    for (const std::string& s : n.writers) w.items.push_back(json_text(s));
  }
  for (const auto& [name, list] : {std::pair<const char*, const std::vector<std::string>*>{"calls", &n.calls}, {"consts", &n.consts}}) {
    if (list->empty()) continue;
    JsonValue& w = v.set(name);
    w.kind = JsonValue::Arr;
    for (const std::string& s : *list) w.items.push_back(json_text(s));
  }
  if (!n.reads.empty()) {
    JsonValue& r = v.set("reads");
    r.kind = JsonValue::Arr;
    for (const WhyNode& k : n.reads) r.items.push_back(why_json(k));
  }
  return v;
}

std::string shorter(const std::string& s) { return s.size() > 60 ? s.substr(0, 57) + "..." : s; }

// What happened inside the fns behind a value, from a probe build's events. Each call holds its arguments, lets and calls in order.
struct CallNode {
  std::string fn, file, ret;
  int line = 0;
  std::vector<std::pair<std::string, std::string>> args;
  struct Item {
    std::string name, value, source;
    int child = -1;
  };
  std::vector<Item> items;
  std::vector<CallNode> calls;
};

std::string line_of(const Project& project, const std::string& file, int line) {
  for (const SourceFile& f : project.files) {
    if (base_name(f.path) != file) continue;
    Span span;
    span.file = int(&f - project.files.data());
    span.line = line;
    return source_line(project, span);
  }
  return "";
}

// One rule's events, as a list of top-level calls.
std::vector<CallNode> trace_calls(const Project& project, const JsonValue& trace, const std::set<std::string>& rules) {
  std::vector<CallNode> out;
  std::vector<CallNode> stack;
  bool wanted = false;
  const JsonValue* events = trace.find("events");
  if (events == nullptr) return out;
  for (const JsonValue& e : events->items) {
    std::string t = e.str("t");
    if (t == "rule") {
      wanted = rules.empty() || rules.count(e.str("name")) != 0;
      continue;
    }
    if (!wanted) continue;
    if (t == "call") {
      CallNode n;
      n.fn = e.str("fn");
      n.file = e.str("file");
      n.line = int(e.num("line"));
      stack.push_back(std::move(n));
    } else if (t == "end" && !stack.empty()) {
      CallNode n = std::move(stack.back());
      stack.pop_back();
      if (stack.empty()) {
        out.push_back(std::move(n));
      } else {
        CallNode::Item item;
        item.child = int(stack.back().calls.size());
        stack.back().items.push_back(item);
        stack.back().calls.push_back(std::move(n));
      }
    } else if (t == "arg" && !stack.empty()) {
      stack.back().args.emplace_back(e.str("name"), write_json(*e.find("value")));
    } else if (t == "let" && !stack.empty()) {
      CallNode::Item item;
      item.name = e.str("name");
      item.value = write_json(*e.find("value"));
      item.source = line_of(project, stack.back().file, int(e.num("line")));
      stack.back().items.push_back(item);
    } else if (t == "ret" && !stack.empty()) {
      stack.back().ret = write_json(*e.find("value"));
    }
  }
  return out;
}

const CallNode* find_call(const std::vector<CallNode>& list, const std::string& fn) {
  for (const CallNode& c : list) {
    if (c.fn == fn) return &c;
    if (const CallNode* hit = find_call(c.calls, fn)) return hit;
  }
  return nullptr;
}

JsonValue call_json(const CallNode& n, int depth) {
  JsonValue v;
  v.set("fn") = json_text(n.fn);
  v.set("at") = json_text(n.file + ":" + std::to_string(n.line));
  JsonValue& args = v.set("args");
  args.kind = JsonValue::Obj;
  for (const auto& [name, value] : n.args) {
    JsonValue parsed;
    parse_json(value, parsed);
    args.set(name) = parsed;
  }
  if (!n.ret.empty()) {
    JsonValue parsed;
    parse_json(n.ret, parsed);
    v.set("returns") = parsed;
  }
  if (depth <= 0) return v;
  JsonValue& body = v.set("body");
  body.kind = JsonValue::Arr;
  for (const CallNode::Item& item : n.items) {
    if (item.child >= 0) {
      body.items.push_back(call_json(n.calls[size_t(item.child)], depth - 1));
      continue;
    }
    JsonValue line;
    line.set("let") = json_text(item.name);
    JsonValue parsed;
    parse_json(item.value, parsed);
    line.set("value") = parsed;
    line.set("source") = json_text(item.source);
    body.items.push_back(line);
  }
  return v;
}

void call_text(const CallNode& n, int depth, int indent) {
  std::string pad(size_t(indent) * 2, ' ');
  std::printf("%s%s(", pad.c_str(), n.fn.c_str());
  bool first = true;
  for (const auto& [name, value] : n.args) {
    std::printf("%s%s=%s", first ? "" : ", ", name.c_str(), shorter(value).c_str());
    first = false;
  }
  std::printf(") -> %s  %s:%d\n", shorter(n.ret).c_str(), n.file.c_str(), n.line);
  if (depth <= 0) return;
  for (const CallNode::Item& item : n.items) {
    if (item.child >= 0) call_text(n.calls[size_t(item.child)], depth - 1, indent + 1);
    else std::printf("%s  %s = %s   [%s]\n", pad.c_str(), item.name.c_str(), shorter(item.value).c_str(), item.source.c_str());
  }
}

void why_text(const WhyNode& n, int depth) {
  std::printf("%s%s", std::string(size_t(depth) * 2, ' ').c_str(), depth > 0 ? "<- " : "");
  std::printf("%s%s%s", n.name.c_str(), n.value.empty() ? "" : " = ", shorter(n.value).c_str());
  if (!n.equation.empty()) std::printf("   [%s]", n.equation.c_str());
  std::printf("  %s\n", n.at.c_str());
  for (const std::string& w : n.writers) std::printf("%s   written by %s\n", std::string(size_t(depth) * 2, ' ').c_str(), w.c_str());
  if (!n.calls.empty()) {
    std::printf("%s   through", std::string(size_t(depth) * 2, ' ').c_str());
    for (const std::string& c : n.calls) std::printf(" %s;", c.c_str());
    std::puts("");
  }
  for (const std::string& c : n.consts) std::printf("%s   const %s\n", std::string(size_t(depth) * 2, ' ').c_str(), c.c_str());
  for (const WhyNode& k : n.reads) why_text(k, depth + 1);
}

void strip_lists(WhyNode& n) {
  n.calls.clear();
  n.consts.clear();
  for (WhyNode& k : n.reads) strip_lists(k);
}

// `why` on a recipe path: what a show line of that path would reach. It needs the file that uses the recipe, and finds it.
int why_recipe(const Args& a) {
  std::string source = a.plain.size() == 2 ? a.plain[1] : "";
  std::string name = a.plain[0].substr(0, a.plain[0].find_first_of("(."));
  if (source.empty() || fs::is_directory(source)) {
    Project look;
    Diagnostics ignored;
    load_project({source.empty() ? "." : source}, look, ignored);
    for (auto& m : look.modules) {
      for (DeclP& d : m->decls) {
        if (d->kind == DK::Recipe && d->name == name) {
          // The kind that wears it is what a path reaches, so prefer the module of its `art` line.
          source = look.files[size_t(m->file)].path;
        }
      }
    }
    for (auto& m : look.modules) {
      for (DeclP& d : m->decls) {
        if (d->kind != DK::Kind) continue;
        for (DeclP& k : d->members) {
          if (k->kind == DK::Art && k->value && k->value->kind == EK::Call && format_expr(*k->value->kids[0]) == name) source = look.files[size_t(m->file)].path;
        }
      }
    }
    if (source.empty() || fs::is_directory(source)) return tool_error(Code::MOL0605, a.plain[0], "no recipe here is named `" + name + "`", a.json);
  }
  std::string base = read_file(source);
  std::error_code ec;
  fs::path dir = fs::temp_directory_path(ec) / ("molten-why-" + std::to_string(::getpid()));
  fs::path real = fs::absolute(source, ec).parent_path();
  fs::create_directories(dir, ec);
  for (const auto& entry : fs::directory_iterator(real, ec)) {
    if (entry.path().extension() == ".mol") fs::copy_file(entry.path(), dir / entry.path().filename(), fs::copy_options::overwrite_existing, ec);
  }
  std::string module_name;
  {
    std::string line;
    std::stringstream in(base);
    while (std::getline(in, line)) {
      if (line.rfind(std::string(kModuleWord) + " ", 0) == 0) module_name = line.substr(std::string(kModuleWord).size() + 1);
    }
  }
  fs::path entry = dir / "why_entry.mol";
  // The path is read as this file reads it, so its `use` lines come too.
  std::string uses = "use " + module_name + "\n";
  {
    std::string line;
    std::stringstream in(base);
    while (std::getline(in, line)) {
      if (line.rfind("use ", 0) == 0) uses += line + "\n";
    }
  }
  std::ofstream(entry, std::ios::binary) << std::string(kModuleWord) + " why.entry\n\n" + uses + "\nshow " + a.plain[0] + "\n";
  Project project;
  Diagnostics diags;
  if (load_project({entry.string()}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) {
    fs::remove_all(dir, ec);
    return report(items, a.json, "error", false);
  }
  Module* module = nullptr;
  for (auto& m : project.modules) {
    if (project.files[size_t(m->file)].requested) module = m.get();
  }
  Decl* show = nullptr;
  for (DeclP& d : module->decls) {
    if (d->kind == DK::Entry) show = d.get();
  }
  if (show->entry_tail == "anim" || show->entry_tail == "sound") {
    fs::remove_all(dir, ec);
    return tool_error(Code::MOL0601, a.plain[0], "`." + show->entry_tail + "` is reserved, and nothing has one yet", a.json);
  }
  Reached reached = reach_from(project, *module);
  std::vector<std::string> lines;
  for (auto& m : project.modules) {
    if (m.get() == module) continue;
    std::function<void(Decl&, const std::string&)> visit = [&](Decl& d, const std::string& prefix) {
      if (reached.keep.count(&d) != 0 && !d.name.empty()) lines.push_back(prefix + d.name + " " + base_name(project.files[size_t(m->file)].path) + ":" + std::to_string(d.span.line));
    };
    for (DeclP& d : m->decls) {
      if (d->kind == DK::Use || d->kind == DK::Module) continue;
      visit(*d, m->name + ".");
      if (d->kind == DK::Kind) {
        for (DeclP& k : d->members) {
          if (k->kind == DK::Rule || k->kind == DK::Var) visit(*k, m->name + "." + d->name + ".");
        }
      }
    }
  }
  for (const auto& entry_parts : reached.parts) {
    for (const Decl* p : entry_parts.second) lines.push_back("part " + p->name + " :" + std::to_string(p->span.line));
  }
  std::sort(lines.begin(), lines.end());
  fs::remove_all(dir, ec);
  if (a.json) {
    std::string out = "{\"path\":" + json_string(a.plain[0]) + ",\"recipe\":" + json_string(show->entry_recipe->name) + ",\"tail\":" + json_string(show->entry_tail) + ",\"reaches\":[";
    for (size_t i = 0; i < lines.size(); i += 1) out += (i > 0 ? "," : "") + json_string(lines[i]);
    std::fputs((out + "]}\n").c_str(), stdout);
  } else {
    std::printf("%s\n", a.plain[0].c_str());
    for (const std::string& line : lines) std::printf("  %s\n", line.c_str());
  }
  return 0;
}

}  // namespace

// `why Ship.cap`: the chain behind a value, with real numbers when a run is named.
int run_why(const Args& a) {
  if (!a.bad.empty() || a.plain.empty() || a.plain.size() > 2) return usage("why takes a path and an optional file or folder", a.json);
  std::string path = a.plain[0];
  std::string where = project_path(a.plain, 1);
  JsonValue replay;
  std::string file = a.opt("replay");
  if (!file.empty()) {
    bool ok = false;
    std::string text = read_file(file, &ok);
    if (!ok || !parse_json(text, replay)) return tool_error(Code::MOL0614, file, "can't read " + file, a.json);
    if (a.plain.size() == 1) where = replay_entry(file, replay);
  }
  Project project;
  Diagnostics diags;
  if (load_project({where}, project, diags)) check_project(project, diags);
  Found found;
  if (path.find('(') == std::string::npos && find_path(project, path, found) && found.owner == nullptr && found.decl->kind == DK::Const && !found.decl->stub) {
    JsonValue out;
    out.set("path") = json_text(path);
    out.set("value") = json_text(found.decl->value ? format_expr(*found.decl->value) : "");
    out.set("at") = json_text(where_of(project, *found.decl));
    out.set("reads") = sites_json(read_sites(project, *found.decl, nullptr, nullptr));
    if (a.json) {
      std::puts(write_json(out).c_str());
    } else {
      std::printf("%s = %s  %s\n", path.c_str(), out.str("value").c_str(), out.str("at").c_str());
      for (const JsonValue& v : out.find("reads")->items) std::printf("  read by %s %s: %s\n", v.str("in").c_str(), v.str("at").c_str(), v.str("line").c_str());
    }
    return 0;
  }
  bool member = path.find('(') == std::string::npos && find_path(project, path, found) && found.owner != nullptr && found.decl->kind != DK::Rule;
  if (!member) {
    if (path.find('(') != std::string::npos) return why_recipe(a);
    Found plain;
    if (find_path(project, path, plain) && plain.decl->kind == DK::Recipe) return why_recipe(a);
    if (find_path(project, path, plain) && !plain.decl->members.empty()) {
      std::string names;
      for (const DeclP& m : plain.decl->members) {
        if (m->kind == DK::Var || m->kind == DK::Let || m->kind == DK::In) names += (names.empty() ? "" : ", ") + m->name;
      }
      return tool_error(Code::MOL0605, where, "`" + path + "` is a whole kind. Ask for a value of it: " + names + ". `molten snapshot --replay FILE " + path + "` shows every row", a.json);
    }
    return tool_error(Code::MOL0605, where, "nothing here is named `" + path + "`", a.json);
  }
  JsonValue row;
  bool have_row = false;
  long long frame = -1;
  long long row_number = found.row >= 0 ? found.row : std::strtoll(a.opt("row", "0").c_str(), nullptr, 10);
  std::string note;
  if (!file.empty()) {
    Slice slice;
    int code = build_slice(replay_entry(file, replay), a.json, slice);
    if (code != -1) return code;
    frame = std::strtoll(a.opt("frame", replay.str("frames")).c_str(), nullptr, 10);
    Ran ran;
    if (!play(slice, file, {frame}, ran) || ran.snapshots.empty()) return tool_error(Code::MOL0614, file, "this run has no frame " + std::to_string(frame), a.json);
    const JsonValue& snap = ran.snapshots.back();
    for (const JsonValue& t : snap.find("tables")->items) {
      if (t.str("name") != found.owner->name) continue;
      if (row_number >= t.num("count")) {
        note = found.owner->name + " has " + t.str("count") + " rows at this frame";
        break;
      }
      row.kind = JsonValue::Obj;
      for (const auto& c : t.find("columns")->fields) row.set(c.first) = c.second.items[size_t(row_number)];
      const JsonValue* lets = snap.find("lets") != nullptr ? snap.find("lets")->find(found.owner->name) : nullptr;
      if (lets != nullptr && size_t(row_number) < lets->items.size()) row.set("lets") = lets->items[size_t(row_number)];
      have_row = true;
    }
  }
  WhyNode root;
  why_node(project, *found.decl, found.owner, have_row ? &row : nullptr, {}, root);
  // Inside the fns: a probe build plays the same run, and tells what each fn got for this row on this frame.
  std::vector<CallNode> inside;
  std::string inside_of;
  if (have_row && !found.decl->name.empty()) {
    Slice probe;
    int code = build_slice(replay_entry(file, replay), a.json, probe, true);
    if (code != -1) return code;
    Ran traced;
    std::string env = "MOLTEN_TRACE=" + shell_quote(found.owner->name + " " + std::to_string(row_number) + " " + std::to_string(frame));
    if (play(probe, file, {}, traced, env)) {
      std::set<std::string> rules;
      if (found.decl->kind == DK::Art) rules.insert(found.owner->name + "." + found.decl->name);
      else if (found.decl->kind == DK::Var || found.decl->kind == DK::In) {
        for (const Site& s : write_sites(project, *found.decl, found.owner)) rules.insert(s.in);
      }
      inside = trace_calls(project, traced.trace, rules);
      inside_of = rules.empty() ? "everything that row ran on this frame" : "";
      for (const std::string& r : rules) inside_of += (inside_of.empty() ? "" : ", ") + r;
    }
  }
  int depth = int(std::strtol(a.opt("depth", "2").c_str(), nullptr, 10));
  std::vector<const CallNode*> shown;
  std::string into = a.opt("into");
  if (!into.empty()) {
    const CallNode* hit = find_call(inside, into);
    if (hit != nullptr) shown.push_back(hit);
    else note += (note.empty() ? "" : " ") + ("no call of `" + into + "` ran here");
  } else {
    for (const CallNode& c : inside) shown.push_back(&c);
  }
  if (a.json) {
    JsonValue out;
    out.set("path") = json_text(path);
    if (frame >= 0) {
      out.set("frame") = json_number(frame);
      out.set("row") = json_number(row_number);
    }
    if (!note.empty()) out.set("note") = json_text(note);
    out.set("chain") = why_json(root);
    JsonValue& calls = out.set("inside");
    calls.kind = JsonValue::Arr;
    for (const CallNode* c : shown) calls.items.push_back(call_json(*c, depth));
    std::puts(write_json(out).c_str());
  } else {
    if (frame >= 0) std::printf("frame %lld, row %lld\n", frame, row_number);
    if (!note.empty()) std::puts(note.c_str());
    // The fns below say more than a list of names would.
    if (!inside.empty()) strip_lists(root);
    why_text(root, 0);
    if (!shown.empty()) std::printf("inside %s (--depth N, --into FN for more):\n", inside_of.c_str());
    for (const CallNode* c : shown) call_text(*c, depth, 1);
  }
  return 0;
}

namespace {

// One piece's source, from its line to where its braces close.
std::string source_block(const Project& project, const Decl& d) {
  std::stringstream in(project.files[size_t(d.span.file)].text);
  std::string line, out;
  int number = 0, depth = 0;
  bool opened = false;
  while (std::getline(in, line)) {
    number += 1;
    if (number < d.span.line) continue;
    out += line + "\n";
    for (char c : line) {
      if (c == '{') {
        depth += 1;
        opened = true;
      }
      if (c == '}') depth -= 1;
    }
    if (!opened || depth <= 0) break;
  }
  return out;
}

}  // namespace

// Maps Molten to the C++ it became and back, and says what an error code means.
int run_explain(const Args& a) {
  if (!a.bad.empty() || a.plain.empty()) return usage("explain takes a path, a CODE, or FILE.hpp:LINE", a.json);
  const std::string& what = a.plain[0];
  if (what.rfind("MOL", 0) == 0) {
    for (const CatalogEntry& c : catalog()) {
      if (what != c.name) continue;
      JsonValue out;
      out.set("code") = json_text(c.name);
      out.set("title") = json_text(c.title);
      out.set("why") = json_text(c.why);
      out.set("fix") = json_text(c.fix);
      std::puts(write_json(out, !a.json).c_str());
      return 0;
    }
    return tool_error(Code::MOL0605, what, "no code is called " + what, a.json);
  }
  size_t colon = what.rfind(':');
  if (colon != std::string::npos && what.find(".hpp") != std::string::npos) {
    std::string file = what.substr(0, colon);
    long long want = std::strtoll(what.c_str() + colon + 1, nullptr, 10);
    bool ok = false;
    std::stringstream in(read_file(file, &ok));
    if (!ok) return tool_error(Code::MOL0603, file, "can't read " + file, a.json);
    std::string line, from, cpp;
    long long number = 0;
    while (std::getline(in, line)) {
      number += 1;
      if (number == want) cpp = line;
      if (number > want) break;
      size_t at = line.find(". From ");
      if (line.rfind("//", 0) == 0 && at != std::string::npos) from = line;
    }
    JsonValue out;
    out.set("cpp") = json_text(cpp);
    size_t at = from.find(". From ");
    std::string source = at == std::string::npos ? "" : from.substr(at + 7);
    source = source.substr(0, source.find_first_of(", "));
    while (!source.empty() && source.back() == '.') source.pop_back();
    out.set("source") = json_text(source);
    out.set("piece") = json_text(from.substr(0, at == std::string::npos ? 0 : at));
    std::puts(write_json(out, !a.json).c_str());
    return 0;
  }
  std::string where = project_path(a.plain, 1);
  Project project;
  Diagnostics diags;
  if (load_project({where}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  Found found;
  if (!find_path(project, what, found)) return tool_error(Code::MOL0605, where, "nothing here is named `" + what + "`", a.json);
  Decl& d = *found.decl;
  Reached reached = reach_from(project, *found.module, true);
  LoweredCpp lowered = lower_cpp(project, *found.module, reached);
  std::string mark = ". From " + where_of(project, d);
  std::string cpp;
  std::stringstream in(lowered.header);
  std::string line;
  bool inside = false;
  while (std::getline(in, line)) {
    if (line.rfind("//", 0) == 0 && line.find(mark) != std::string::npos) {
      size_t after = line.find(mark) + mark.size();
      if (after >= line.size() || line[after] == '.' || line[after] == ',') inside = true;
    }
    if (inside) {
      if (line.empty()) break;
      cpp += line + "\n";
    }
  }
  std::string note;
  if (cpp.empty() && d.kind == DK::Let) note = "a let has no C++ of its own: it's a local at the top of each loop that reads it";
  if (cpp.empty() && (d.kind == DK::Var || d.kind == DK::In || d.kind == DK::Key)) note = "a field is a column of its table: t." + d.name + "[r]";
  JsonValue out;
  out.set("path") = json_text(what);
  out.set("kind") = json_text(decl_word(d));
  out.set("at") = json_text(where_of(project, d));
  out.set("source") = json_text(source_block(project, d));
  out.set("cpp") = json_text(cpp);
  if (!note.empty()) out.set("note") = json_text(note);
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else {
    std::printf("%s, %s\n%s\n%s%s\n", what.c_str(), where_of(project, d).c_str(), source_block(project, d).c_str(), cpp.c_str(), note.c_str());
  }
  return 0;
}

// What fits a target, by the fixed rules: the heaviest weight goes first, extra (4) then loose, close and faithful, the lowest rank first in each.
// There's no target to weigh yet, so a piece's cost is the C++ it became. That's a stand-in, and the report says so.
int run_fit(const Args& a) {
  if (!a.bad.empty() || a.plain.empty()) return usage("fit takes an entry .mol, --target and an optional --budget BYTES", a.json);
  std::string target = a.target.empty() ? "desktop" : a.target;
  // A target with real budgets fits on them. The old names below are planning stand-ins.
  if (const TargetProfile* t = target_list().find(target)) {
    // Every core piece happens here, every `need` piece has its part, and the cut lowers, before anything is weighed.
    // A stand-in (`--cut`) is measured as that other cut, so this machine's own isn't lowered for it.
    Items stop = grid_problems(support_grid({a.plain[0]}, {t}, a.opt("cut").empty()), false);
    if (!stop.empty()) return report(stop, a.json, "error", false);
    if (t->cls == "tiles-16") return run_fit_tiles16(a);
    if (!t->budgets.empty() || find_class(t->cls)->shares_c) return run_fit_target(a);
  }
  static const std::set<std::string> targets = {"desktop", "phone", "n64", "gbc", "browser", "web", "chain", "steam", "apple", "android", "switch", "server"};
  if (targets.count(target) == 0) return tool_error(Code::MOL0504, "<command line>", "`" + target + "` isn't a target", a.json);
  Project project;
  Diagnostics diags;
  if (load_project({a.plain[0]}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  Module* module = nullptr;
  for (auto& m : project.modules) {
    if (project.files[size_t(m->file)].requested) module = m.get();
  }
  Reached reached = reach_from(project, *module, false);
  reached.tools = true;
  std::vector<Module*> order = {module};
  std::map<Module*, LoweredCpp> lowered;
  lower_all(project, reached, order, lowered);

  struct Piece {
    std::string path, tier, lowers_to;
    int weight = 0;
    int rank = 0;
    long long bytes = 0;
    std::string state = "kept";
  };
  std::vector<Piece> pieces;
  std::set<std::string> wrapped;
  long long budget = target == "chain" ? 2000000 : -1;
  if (!a.opt("budget").empty()) budget = std::strtoll(a.opt("budget").c_str(), nullptr, 10);
  std::map<std::string, std::pair<const Decl*, const Decl*>> draws;
  for (Module* m : order) {
    for (const DeclP& d : m->decls) {
      if (d->kind != DK::Kind) continue;
      for (const DeclP& k : d->members) {
        if (k->kind == DK::Draw || k->kind == DK::Show) draws[d->name + ": " + piece_header(*k)] = {k.get(), d.get()};
      }
    }
  }
  for (Module* m : order) {
    for (const auto& [path, bytes] : lowered[m].world.costs) {
      Piece p;
      p.path = path;
      p.bytes = static_cast<long long>(bytes);
      p.tier = "core";
      p.weight = project.weight_default.value;
      auto hit = draws.find(path);
      if (hit != draws.end()) {
        const Decl& line = *hit->second.first;
        p.weight = line_weight(line, *hit->second.second, project.weight_default.value);
        p.tier = tier_text(line);
        p.rank = line.rank.empty() ? 0 : std::atoi(line.rank.c_str());
        if (line.else_value) p.lowers_to = format_expr(*line.else_value);
      }
      pieces.push_back(p);
    }
    wrapped.insert(lowered[m].world.stubs.begin(), lowered[m].world.stubs.end());
  }
  long long total = 0;
  for (const Piece& p : pieces) total += p.bytes;
  long long used = total;
  // Lowest rank first in each tier. Bytes never break a tie: a tie at the line is the author's to settle.
  std::vector<Piece*> queue;
  for (int weight : {4, 3, 2, 1}) {
    std::vector<Piece*> these;
    for (Piece& p : pieces) {
      if (p.weight == weight) these.push_back(&p);
    }
    std::stable_sort(these.begin(), these.end(), [](const Piece* x, const Piece* y) { return x->rank < y->rank; });
    queue.insert(queue.end(), these.begin(), these.end());
  }
  std::string tie;
  for (size_t i = 0; i < queue.size() && budget >= 0 && used > budget; i += 1) {
    Piece& p = *queue[i];
    if (i + 1 < queue.size() && queue[i + 1]->weight == p.weight && queue[i + 1]->rank == p.rank && used - p.bytes <= budget && used - queue[i + 1]->bytes <= budget) tie = p.path + " and " + queue[i + 1]->path;
    p.state = p.lowers_to.empty() ? "dropped" : "lowered";
    used -= p.bytes;
  }
  if (!tie.empty()) return tool_error(Code::MOL0513, a.plain[0], tie + " tie at the line for " + target, a.json);
  if (budget >= 0 && used > budget) return tool_error(Code::MOL0512, a.plain[0], "core alone is " + std::to_string(used) + " bytes, and " + target + " has " + std::to_string(budget), a.json);
  JsonValue out;
  out.set("target") = json_text(target);
  out.set("unit") = json_text("bytes of lowered C++, a stand-in until this target builds");
  if (budget >= 0) {
    out.set("budget") = json_number(budget);
    out.set("room") = json_number(budget - used);
  } else {
    out.set("budget");
    out.set("room");
  }
  out.set("total") = json_number(total);
  out.set("used") = json_number(used);
  for (const char* state : {"kept", "lowered", "dropped"}) {
    JsonValue& list = out.set(state);
    list.kind = JsonValue::Arr;
    for (const Piece& p : pieces) {
      if (p.state != state) continue;
      JsonValue v;
      v.set("path") = json_text(p.path);
      v.set("tier") = json_text(p.tier);
      v.set("level") = json_text(weight_word(p.weight));
      v.set("weight") = json_number(p.weight);
      v.set("rank") = json_number(p.rank);
      v.set("bytes") = json_number(p.bytes);
      if (!p.lowers_to.empty()) v.set("else") = json_text(p.lowers_to);
      list.items.push_back(v);
    }
  }
  JsonValue& stuck = out.set("wrapped");
  stuck.kind = JsonValue::Arr;
  for (const std::string& s : wrapped) stuck.items.push_back(json_text(s));
  out.set("reachesSmallTargets").kind = JsonValue::Bool;
  out.set("reachesSmallTargets").yes = wrapped.empty();
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else {
    std::printf("%s: %lld of %lld bytes of C++ kept", target.c_str(), used, total);
    if (budget >= 0) std::printf(", room %lld", budget - used);
    std::printf("\nkept %zu, lowered %zu, dropped %zu, wrapped %zu\n", out.find("kept")->items.size(), out.find("lowered")->items.size(), out.find("dropped")->items.size(), wrapped.size());
    for (const char* state : {"lowered", "dropped"}) {
      for (const JsonValue& p : out.find(state)->items) std::printf("  %s %s\n", state, p.str("path").c_str());
    }
  }
  return 0;
}

}  // namespace molten
