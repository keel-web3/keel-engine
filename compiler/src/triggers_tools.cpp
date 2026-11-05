// `molten triggers`, `molten graph` and `molten edit`: the trigger palette and the logic graph, both read from the game's
// own declarations, and one undoable op on its source through the formatter. See triggers.hpp.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <unistd.h>

#include "cameras.hpp"
#include "check.hpp"
#include "format.hpp"
#include "json.hpp"
#include "level.hpp"
#include "parser.hpp"
#include "project_file.hpp"
#include "tools.hpp"
#include "triggers.hpp"
#include "tables.hpp"
#include "target.hpp"
#include "targets.hpp"

namespace molten {

namespace fs = std::filesystem;

std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity);
void print_diagnostic(const Diagnostic& d, const std::string& file);

namespace {

std::string unquote(const std::string& s) { return s.size() >= 2 && s.front() == '"' ? s.substr(1, s.size() - 2) : s; }
std::string q(const std::string& s) { return json_string(s); }
std::string span_json(const Span& s) {
  return "{\"line\":" + std::to_string(s.line) + ",\"col\":" + std::to_string(s.col) + ",\"endLine\":" + std::to_string(s.end_line) + ",\"endCol\":" + std::to_string(s.end_col) + "}";
}

// --- Ids: from names only, so they hold across fmt and reordering. ---

// A node of the graph: a kind, a state, a flow (screen), or a rule, on or action in one. Triggers are its `on` nodes.
struct Node {
  std::string id, type, name;
  Decl* decl = nullptr;
  Decl* owner = nullptr;  // A member's kind, state or screen.
  Module* module = nullptr;
};

std::string base_id(const Decl& d, const Decl* owner) {
  if (owner == nullptr) return d.name;
  if (d.kind == DK::Rule) return owner->name + ".rule." + d.name;
  if (d.kind == DK::Action) return owner->name + ".action." + d.name;
  std::string id = owner->name + ".on." + d.name + (d.region.empty() ? "" : "(" + unquote(d.region) + ")");
  return id + (d.trigger_name.empty() ? "" : " " + d.trigger_name);
}

// Every node of these modules, in file order, each with its id. A second node with the same id gets #2, and so on.
std::vector<Node> nodes_of(const std::vector<Module*>& modules) {
  std::vector<Node> out;
  std::map<std::string, int> seen;
  auto add = [&](Node n) {
    int& count = seen[n.id];
    count += 1;
    if (count > 1) n.id += "#" + std::to_string(count);
    out.push_back(std::move(n));
  };
  for (Module* m : modules) {
    for (const DeclP& d : m->decls) {
      if (d->hidden || (d->kind != DK::Kind && d->kind != DK::State && d->kind != DK::Screen)) continue;
      add({base_id(*d, nullptr), d->kind == DK::Kind ? "kind" : d->kind == DK::State ? "state" : "flow", d->name, d.get(), nullptr, m});
      for (const DeclP& x : d->members) {
        if (x->hidden || (x->kind != DK::Rule && x->kind != DK::On && x->kind != DK::Action)) continue;
        add({base_id(*x, d.get()), x->kind == DK::Rule ? "rule" : x->kind == DK::On ? "on" : "action", x->name, x.get(), d.get(), m});
      }
    }
  }
  return out;
}

std::vector<Module*> modules_of(Project& p) {
  std::vector<Module*> out;
  for (auto& m : p.modules) out.push_back(m.get());
  return out;
}

const Node* node_named(const std::vector<Node>& nodes, const std::string& id) {
  for (const Node& n : nodes) {
    if (n.id == id) return &n;
  }
  return nullptr;
}

// --- Text of a piece, in the one format. ---

std::string dedent(const std::string& text, size_t by) {
  std::istringstream in(text);
  std::string out;
  for (std::string line; std::getline(in, line);) out += (line.size() >= by ? line.substr(by) : line) + "\n";
  while (!out.empty() && out.back() == '\n') out.pop_back();
  return out;
}

// A statement as `fmt` writes it, at no indent. It's moved into a scratch rule and back.
std::string stmt_text(StmtP& s) {
  Module m;
  m.name = m.short_name = "edit";
  auto kind = std::make_unique<Decl>();
  kind->kind = DK::Kind;
  kind->name = "K";
  auto rule = std::make_unique<Decl>();
  rule->kind = DK::Rule;
  rule->name = "r";
  rule->body.stmts.push_back(std::move(s));
  kind->members.push_back(std::move(rule));
  m.decls.push_back(std::move(kind));
  std::string text = format_module(m);
  s = std::move(m.decls[0]->members[0]->body.stmts[0]);
  // module edit / blank / kind K { / rule r { / ... / } / }
  size_t open = text.find("rule r {\n");
  size_t close = text.rfind("\n  }\n}");
  if (open == std::string::npos || close == std::string::npos) return "";
  return dedent(text.substr(open + 9, close - open - 9), 4);
}

// A member (a whole `on`, say) as fmt writes it, at no indent.
std::string member_text(DeclP& d) {
  Module m;
  m.name = m.short_name = "edit";
  auto kind = std::make_unique<Decl>();
  kind->kind = DK::Kind;
  kind->name = "K";
  kind->members.push_back(std::move(d));
  m.decls.push_back(std::move(kind));
  std::string text = format_module(m);
  d = std::move(m.decls[0]->members[0]);
  size_t open = text.find("kind K {\n");
  size_t close = text.rfind("\n}");
  if (open == std::string::npos || close == std::string::npos) return "";
  return dedent(text.substr(open + 9, close - open - 9), 2);
}

// Molten text an op gives, read as the piece it says. Null with why when it doesn't parse as one.
std::unique_ptr<Module> parse_piece(const std::string& text, std::string& why) {
  Diagnostics diags;
  auto m = parse_module(text, 0, diags);
  if (!m) {
    for (const Diagnostic& d : diags.all()) why = d.message;
    if (why.empty()) why = "it doesn't parse";
  }
  return m;
}
StmtP parse_stmt(const std::string& text, std::string& why) {
  auto m = parse_piece("module edit\n\nkind K {\n  rule r {\n" + text + "\n  }\n}\n", why);
  if (!m || m->decls.size() < 2 || m->decls[1]->members.empty() || m->decls[1]->members[0]->body.stmts.size() != 1) {
    if (why.empty()) why = "it's one statement: an assignment, send, spawn, end, let, if or for";
    return nullptr;
  }
  return std::move(m->decls[1]->members[0]->body.stmts[0]);
}
ExprP parse_cond(const std::string& text, std::string& why) {
  auto m = parse_piece("module edit\n\nkind K {\n  rule r when " + text + " {\n  }\n}\n", why);
  if (!m || m->decls.size() < 2 || m->decls[1]->members.empty() || !m->decls[1]->members[0]->cond) {
    if (why.empty()) why = "it's one condition";
    return nullptr;
  }
  return std::move(m->decls[1]->members[0]->cond);
}
DeclP parse_member(const std::string& text, std::string& why) {
  auto m = parse_piece("module edit\n\nkind K {\n" + text + "\n}\n", why);
  if (!m || m->decls.size() < 2 || m->decls[1]->members.size() != 1) {
    if (why.empty()) why = "it's one member";
    return nullptr;
  }
  return std::move(m->decls[1]->members[0]);
}

// --- The checked game, for the palette and the graph. ---

struct Game {
  Project project;
  Items problems;
  bool loaded = false;
};

std::string entry_of(const Args& a, size_t at) {
  if (a.plain.size() > at) return a.plain[at];
  ProjectFile p = find_project_file(".");
  return p.found && p.error.empty() ? p.entry : "";
}

void load(const std::string& entry, Game& g) {
  Diagnostics diags;
  g.loaded = load_project({entry}, g.project, diags);
  if (g.loaded) check_project(g.project, diags);
  g.problems = all_errors(g.project, diags);
}

// The machines `molten check` plays each target section through (a class section on each machine of its class).
std::vector<std::string> section_plays(const Project& project) {
  std::vector<std::string> plays;
  for (const std::string& target : targets_in(project)) {
    const std::string cls = class_of_section(target);
    for (const TargetProfile& t : target_list().targets) {
      if (!cls.empty() && t.cls == cls && std::find(plays.begin(), plays.end(), t.id) == plays.end()) plays.push_back(t.id);
    }
    if (cls.empty() && std::find(plays.begin(), plays.end(), target) == plays.end()) plays.push_back(target);
  }
  return plays;
}

// The game's errors on each of those machines, so an edit that breaks a cut (a kind renamed in a section, an override
// the cut's base can't take) is refused as one that breaks the shared game is.
Items section_problems(const std::string& entry, const std::vector<std::string>& plays) {
  Items out;
  for (const std::string& target : plays) {
    set_active_section(target);
    Game cut;
    load(entry, cut);
    for (auto& item : cut.problems) out.push_back(item);
  }
  set_active_section("");
  return out;
}

std::string type_text(const Decl& d) {
  if (d.type) return format_type(*d.type);
  return "";
}

// Each statement and expression under a body, the region `on`s' moved ones included.
void walk_stmts(const std::vector<Stmt*>& stmts, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr);
void walk_expr(const Expr& e, const std::function<void(const Expr&)>& on_expr) {
  on_expr(e);
  for (const ExprP& k : e.kids) walk_expr(*k, on_expr);
  for (const ExprP& k : e.parts) walk_expr(*k, on_expr);
}
void walk_block(const Block& b, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr) {
  std::vector<Stmt*> list;
  for (const StmtP& s : b.stmts) list.push_back(s.get());
  walk_stmts(list, on_stmt, on_expr);
}
void walk_stmts(const std::vector<Stmt*>& stmts, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr) {
  for (const Stmt* s : stmts) {
    on_stmt(*s);
    if (s->a) walk_expr(*s->a, on_expr);
    if (s->b) walk_expr(*s->b, on_expr);
    for (const FieldInit& f : s->fields) {
      if (f.value) walk_expr(*f.value, on_expr);
    }
    walk_block(s->then_block, on_stmt, on_expr);
    walk_block(s->else_block, on_stmt, on_expr);
  }
}
void walk_node(const Decl& d, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr) {
  if (d.cond) walk_expr(*d.cond, on_expr);
  if (d.moved_cond != nullptr) walk_expr(*d.moved_cond, on_expr);
  if (d.every) walk_expr(*d.every, on_expr);
  if (d.aside && !d.moved.empty()) walk_stmts(d.moved, on_stmt, on_expr);
  else walk_block(d.body, on_stmt, on_expr);
}

// The owner (kind or state) a member read or write lands in.
const Decl* owner_of(const Expr& e) {
  if (e.decl == nullptr) return nullptr;
  return e.decl->owner;
}

std::string trigger_json(const Node& n, const std::string& file) {
  const Decl& d = *n.decl;
  std::string actions;
  auto stmts = [&](const std::vector<Stmt*>& list) {
    for (Stmt* s : list) {
      StmtP held(s);
      actions += (actions.empty() ? "" : ",") + q(stmt_text(held));
      (void)held.release();
    }
  };
  if (d.aside && !d.moved.empty()) {
    stmts(d.moved);
  } else {
    std::vector<Stmt*> list;
    for (const StmtP& s : d.body.stmts) list.push_back(s.get());
    stmts(list);
  }
  const Expr* cond = d.cond ? d.cond.get() : d.moved_cond;
  return "{\"id\":" + q(n.id) + ",\"owner\":" + q(n.owner->name) + ",\"event\":" + q(d.name) + ",\"region\":" + (d.region.empty() ? "null" : q(unquote(d.region))) +
         ",\"name\":" + (d.trigger_name.empty() ? "null" : q(unquote(d.trigger_name))) + ",\"folder\":" + (d.trigger_folder.empty() ? "null" : q(unquote(d.trigger_folder))) +
         ",\"on\":" + (d.trigger_off ? "false" : "true") + ",\"when\":" + (cond != nullptr ? q(format_expr(*cond)) : "null") + ",\"actions\":[" + actions + "],\"file\":" + q(file) +
         ",\"span\":" + span_json(d.extent) + "}";
}

// The level's region names, for the palette.
std::vector<std::string> region_names(const Project& p) {
  std::vector<std::string> out;
  if (p.level_text.empty()) return out;
  Level level;
  std::vector<LevelProblem> problems;
  if (read_level(p.level_text, level, problems)) {
    for (const LevelRegion& r : level.regions) out.push_back(r.name);
  }
  return out;
}

bool has_xy(const Decl& kind) {
  int found = 0;
  for (const DeclP& m : kind.members) {
    if ((m->kind == DK::Var || m->kind == DK::Let || m->kind == DK::In) && (m->name == "x" || m->name == "y")) found += 1;
  }
  return found >= 2;
}

}  // namespace

// --- molten triggers ENTRY: what a trigger can be made of, and the triggers there are. ---

int run_triggers(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  const std::string entry = entry_of(a, 0);
  if (entry.empty()) return usage("triggers takes an ENTRY, or a molten.json with one", a.json);
  Game g;
  load(entry, g);
  if (!g.loaded || !g.problems.empty()) return report(g.problems, a.json, "error", false);
  std::vector<std::string> regions = region_names(g.project);
  std::string events, owners, actions, fns, triggers;
  auto add = [](std::string& list, const std::string& item) { list += (list.empty() ? "\n" : ",\n") + item; };
  for (auto& m : g.project.modules) {
    const std::string file = g.project.files[size_t(m->file)].path;
    for (const DeclP& d : m->decls) {
      if (d->hidden) continue;
      if (d->kind == DK::Event) {
        std::string fields;
        for (const Param& p : d->params) fields += std::string(fields.empty() ? "" : ",") + "{\"name\":" + q(p.name) + ",\"type\":" + q(p.type ? format_type(*p.type) : "") + "}";
        add(events, "{\"name\":" + q(d->name) + ",\"module\":" + q(m->name) + ",\"fields\":[" + fields + "],\"on\":" + q("on " + d->name + "(e)") + "}");
        std::string sent;
        for (const Param& p : d->params) sent += std::string(sent.empty() ? "" : ", ") + p.name + ": VALUE";
        add(actions, "{\"form\":\"send\",\"event\":" + q(d->name) + ",\"template\":" + q("send KEY " + d->name + " { " + sent + " }") + "}");
      } else if (d->kind == DK::Fn && !d->stub) {
        std::string params;
        for (const Param& p : d->params) params += std::string(params.empty() ? "" : ",") + "{\"name\":" + q(p.name) + ",\"type\":" + q(p.type ? format_type(*p.type) : "") + "}";
        add(fns, "{\"name\":" + q(d->name) + ",\"module\":" + q(m->name) + ",\"params\":[" + params + "],\"returns\":" + q(d->ret ? format_type(*d->ret) : "") + "}");
      } else if (d->kind == DK::Kind || d->kind == DK::State) {
        std::string fields, ins;
        for (const DeclP& x : d->members) {
          if (x->hidden) continue;
          const char* what = x->kind == DK::Var ? "var" : x->kind == DK::Let ? "let" : x->kind == DK::In ? "in" : x->kind == DK::Key ? "key" : nullptr;
          if (what == nullptr) continue;
          fields += std::string(fields.empty() ? "" : ",") + "{\"name\":" + q(x->name) + ",\"what\":\"" + what + "\",\"type\":" + q(type_text(*x)) + ",\"writable\":" + (x->kind == DK::Var ? "true" : "false") + "}";
          if (x->kind == DK::In || x->kind == DK::Key) ins += std::string(ins.empty() ? "" : ", ") + x->name + ": VALUE";
        }
        const bool kind = d->kind == DK::Kind;
        add(owners, "{\"name\":" + q(d->name) + ",\"what\":\"" + (kind ? "kind" : "state") + "\",\"module\":" + q(m->name) + ",\"file\":" + q(file) +
                        ",\"regionEvents\":" + (kind && has_xy(*d) ? "true" : "false") + ",\"fields\":[" + fields + "]}");
        if (kind) add(actions, "{\"form\":\"spawn\",\"kind\":" + q(d->name) + ",\"template\":" + q("spawn " + d->name + " { " + ins + " }") + "}");
      }
    }
  }
  add(actions, "{\"form\":\"set\",\"template\":\"FIELD = VALUE\"}");
  add(actions, "{\"form\":\"end\",\"template\":\"end\"}");
  std::vector<Module*> mods = modules_of(g.project);
  for (const Node& n : nodes_of(mods)) {
    if (n.type == "on") add(triggers, trigger_json(n, g.project.files[size_t(n.module->file)].path));
  }
  std::string region_list;
  for (const std::string& r : regions) region_list += std::string(region_list.empty() ? "" : ",") + q(r);
  for (const char* e : {"enter", "leave"}) {
    if (!regions.empty()) add(events, std::string("{\"name\":\"") + e + "\",\"region\":true,\"fields\":[],\"on\":" + q(std::string("on ") + e + "(region \"" + regions[0] + "\")") + "}");
  }
  // The game's cameras (M16): a trigger switches to one by making its `when` hold, the last that holds is live.
  std::string cameras;
  for (const CamPlan& c : camera_plan(g.project, nullptr).cams) add(cameras, camera_json(c));
  const std::string out = "{\"schema\":\"molten-triggers@1\",\"entry\":" + q(entry) + ",\"regions\":[" + region_list + "],\"events\":[" + events + "],\"owners\":[" + owners + "],\"actions\":[" + actions +
                          "],\"fns\":[" + fns + "],\"syntax\":" + q("on EVENT(e) [trigger \"NAME\"] [folder \"FOLDER\"] [off] [when CONDITION] { ACTIONS }") + ",\"triggers\":[" + triggers + "]" +
                          (cameras.empty() ? std::string() : ",\"cameras\":[" + cameras + "]") + "}\n";
  if (a.json) {
    std::fputs(out.c_str(), stdout);
  } else {
    for (const Node& n : nodes_of(mods)) {
      if (n.type == "on") std::printf("%s\n", n.id.c_str());
    }
  }
  return 0;
}

// --- molten graph ENTRY: states, flows, rules and on handlers, and what joins them. ---

int run_graph(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  const std::string entry = entry_of(a, 0);
  if (entry.empty()) return usage("graph takes an ENTRY, or a molten.json with one", a.json);
  Game g;
  load(entry, g);
  if (!g.loaded || !g.problems.empty()) return report(g.problems, a.json, "error", false);
  std::vector<Module*> mods = modules_of(g.project);
  std::vector<Node> nodes = nodes_of(mods);
  std::map<const Decl*, std::string> id_of;
  for (const Node& n : nodes) id_of[n.decl] = n.id;
  std::string node_list, edge_list;
  std::set<std::string> edges;
  auto edge = [&](const std::string& from, const std::string& to, const std::string& type, const std::string& extra) {
    const std::string e = "{\"from\":" + q(from) + ",\"to\":" + q(to) + ",\"type\":\"" + type + "\"" + extra + "}";
    if (edges.insert(e).second) edge_list += (edge_list.empty() ? "\n" : ",\n") + e;
  };
  // Who writes which var with which enum value, for transitions.
  struct Write {
    std::string from;
    const Decl* var;
    std::string value;
  };
  std::vector<Write> writes;
  for (const Node& n : nodes) {
    const std::string file = g.project.files[size_t(n.module->file)].path;
    std::string extra;
    if (n.type == "on") {
      const Decl& d = *n.decl;
      extra = ",\"event\":" + q(d.name) + ",\"region\":" + (d.region.empty() ? "null" : q(unquote(d.region))) + ",\"trigger\":" + (d.trigger_name.empty() ? "null" : q(unquote(d.trigger_name))) +
              ",\"folder\":" + (d.trigger_folder.empty() ? "null" : q(unquote(d.trigger_folder))) + ",\"on\":" + (d.trigger_off ? "false" : "true");
    }
    // A rule, on or action a derived kind takes from its base unchanged: the base's node, where its code is edited.
    if (n.owner != nullptr && n.decl->inherited != nullptr && n.decl->origin_kind != n.owner && id_of.count(n.decl->inherited)) extra += ",\"inherited\":" + q(id_of[n.decl->inherited]);
    node_list += (node_list.empty() ? "\n" : ",\n") + std::string("{\"id\":") + q(n.id) + ",\"type\":\"" + n.type + "\",\"name\":" + q(n.name) + ",\"owner\":" + (n.owner ? q(id_of[n.owner]) : "null") +
                 ",\"module\":" + q(n.module->name) + ",\"file\":" + q(file) + ",\"span\":" + span_json(n.decl->extent) + extra + "}";
    if (n.owner == nullptr && n.type != "flow") continue;
    const std::string from = n.id;
    walk_node(
        *n.decl,
        [&](const Stmt& s) {
          if (s.kind == SK::Assign && s.a && s.a->decl != nullptr && s.a->decl->kind == DK::Var && s.a->decl->owner != nullptr && id_of.count(s.a->decl->owner)) {
            edge(from, id_of[s.a->decl->owner], "writes", ",\"field\":" + q(s.a->decl->name));
            if (s.b && s.b->kind == EK::Name) writes.push_back({from, s.a->decl, s.b->text});
          }
          if (s.kind == SK::Spawn && s.event != nullptr && id_of.count(s.event)) edge(from, id_of[s.event], "spawns", "");
          if (s.kind == SK::Send) {
            for (const Node& to : nodes) {
              if (to.type == "on" && to.decl->name == s.name && to.decl->region.empty()) edge(from, to.id, "sends", ",\"event\":" + q(s.name));
            }
          }
        },
        [&](const Expr& e) {
          const Decl* owner = owner_of(e);
          if (owner == nullptr || e.decl == nullptr || !id_of.count(owner)) return;
          if (e.decl->kind != DK::Var && e.decl->kind != DK::Let && e.decl->kind != DK::In && e.decl->kind != DK::Key) return;
          edge(from, id_of[owner], "reads", ",\"field\":" + q(e.decl->name));
        });
  }
  // A transition: a node writes VAR = VALUE, and another runs when VAR == VALUE.
  for (const Node& to : nodes) {
    const Expr* cond = to.decl->cond ? to.decl->cond.get() : to.decl->moved_cond;
    if (cond == nullptr || cond->kind != EK::Binary || cond->text != "==" || cond->kids.size() != 2) continue;
    const Expr* var = cond->kids[0].get();
    const Expr* value = cond->kids[1].get();
    if (var->decl == nullptr) std::swap(var, value);
    if (var->decl == nullptr || value->kind != EK::Name) continue;
    for (const Write& w : writes) {
      if (w.var == var->decl && w.value == value->text && w.from != to.id) edge(w.from, to.id, "transition", ",\"field\":" + q(var->decl->name) + ",\"value\":" + q(value->text));
    }
  }
  // M21: a derived kind to its base, and a field whose value names a kind (a tech tree's requires) to that kind.
  std::map<std::string, std::string> kind_ids;
  for (const Node& n : nodes) {
    if (n.owner == nullptr && n.type != "flow") kind_ids[n.decl->name] = n.id;
  }
  for (const Node& n : nodes) {
    if (n.owner != nullptr || n.type == "flow") continue;
    if (n.decl->base_decl != nullptr && id_of.count(n.decl->base_decl)) edge(n.id, id_of[n.decl->base_decl], "from", "");
    for (const DeclP& m : n.decl->members) {
      if (m->hidden || (m->kind != DK::Var && m->kind != DK::Let) || !m->value) continue;
      const Expr* v = m->value.get();
      while (v->kind == EK::Paren) v = v->kids[0].get();
      if (v->kind == EK::Name && v->ref == Ref::Enum && kind_ids.count(v->text) && kind_ids[v->text] != n.id) edge(n.id, kind_ids[v->text], "refers", ",\"field\":" + q(m->name));
    }
  }
  const std::string out = "{\"schema\":\"molten-graph@1\",\"entry\":" + q(entry) +
                          ",\"nodeTypes\":[\"kind\",\"state\",\"flow\",\"rule\",\"on\",\"action\",\"material\"],\"edgeTypes\":[\"reads\",\"writes\",\"spawns\",\"sends\",\"transition\",\"from\",\"refers\"],\"nodes\":[" +
                          node_list + "],\"edges\":[" + edge_list + "]}\n";
  if (a.json) {
    std::fputs(out.c_str(), stdout);
  } else {
    for (const Node& n : nodes) std::printf("%s %s\n", n.type.c_str(), n.id.c_str());
  }
  return 0;
}

// --- molten edit ENTRY OP: one op on the source, through the formatter, checked first, with the op that undoes it. ---

namespace {

LJ ljs(const std::string& s) {
  LJ v;
  v.kind = LJ::Str;
  v.text = s;
  return v;
}
LJ ljn(long long n) {
  LJ v;
  v.kind = LJ::Num;
  v.text = std::to_string(n);
  return v;
}
LJ ljb(bool b) {
  LJ v;
  v.kind = LJ::Bool;
  v.yes = b;
  return v;
}
LJ ljo(std::vector<std::pair<std::string, LJ>> fields) {
  LJ v;
  v.kind = LJ::Obj;
  v.fields = std::move(fields);
  return v;
}
std::string field_text(const LJ& op, const char* name) {
  const LJ* f = op.find(name);
  return f != nullptr && f->kind == LJ::Str ? f->text : "";
}
LJ quoted_or_null(const std::string& q) {
  if (q.empty()) return LJ{};
  return ljs(unquote(q));
}

bool write_beside_file(const std::string& path, const std::string& text) {
  std::error_code ec;
  fs::path real(path);
  fs::path temp = real.parent_path() / ("." + real.filename().string() + "." + std::to_string(getpid()) + ".tmp");
  {
    std::ofstream out(temp, std::ios::binary);
    out << text;
    out.close();
    if (!out) {
      fs::remove(temp, ec);
      return false;
    }
  }
  fs::rename(temp, real, ec);
  if (ec) fs::remove(temp, ec);
  return !ec;
}

std::string key_of(const std::pair<Diagnostic, std::string>& item) {
  return std::string(catalog_entry(item.first.code).name) + " " + item.first.message;
}

struct SourceEdit {
  LJ inverse;
  std::string error;
  Code code = Code::MOL0808;
};

// The body an action op adds to or takes from: a trigger's, a rule's or an action's.
Block* body_of(Decl& d) { return &d.body; }

std::string quote_text(const std::string& s) { return json_string(s); }

// Applies one op to a freshly parsed module. `nodes` are its nodes.
void apply_source(Module& m, std::vector<Node>& nodes, const LJ& op, SourceEdit& e) {
  const std::string name = field_text(op, "op");
  auto fail = [&](const std::string& why) { e.error = why; };
  auto find = [&](const char* field) -> Node* {
    const std::string id = field_text(op, field);
    for (Node& n : nodes) {
      if (n.id == id) return &n;
    }
    fail(id.empty() ? std::string(name + " names a node by \"") + field + "\": `molten triggers` and `molten graph` list the ids" : "there's no " + id + ": `molten graph` lists the ids");
    return nullptr;
  };
  auto index_of = [&](const Node& n) -> size_t {
    for (size_t i = 0; i < n.owner->members.size(); i += 1) {
      if (n.owner->members[i].get() == n.decl) return i;
    }
    return 0;
  };
  auto new_id = [&](Decl* owner, Decl* d) {
    std::vector<Module*> one{&m};
    for (const Node& n : nodes_of(one)) {
      if (n.decl == d) return n.id;
    }
    (void)owner;
    return std::string();
  };
  if (name == "add-trigger") {
    const LJ* owner_field = op.find("owner");
    Node* owner = nullptr;
    for (Node& n : nodes) {
      if (owner_field != nullptr && n.owner == nullptr && n.id == owner_field->text && (n.type == "kind" || n.type == "state")) owner = &n;
    }
    if (owner == nullptr) return fail("add-trigger takes \"owner\": a kind or state the source has");
    DeclP made;
    std::string why;
    if (const std::string text = field_text(op, "text"); !text.empty()) {
      made = parse_member(text, why);
      if (!made || made->kind != DK::On) return fail("\"text\" is one `on`: " + why);
    } else {
      const std::string event = field_text(op, "event");
      if (event.empty()) return fail("add-trigger takes \"event\" (and \"region\" for enter and leave), or the whole `on` as \"text\"");
      std::string line = "on " + event + (op.find("region") != nullptr ? "(region " + quote_text(field_text(op, "region")) + ")" : "(" + (field_text(op, "bind").empty() ? std::string("e") : field_text(op, "bind")) + ")");
      if (!field_text(op, "name").empty()) line += " trigger " + quote_text(field_text(op, "name"));
      if (!field_text(op, "folder").empty()) line += " folder " + quote_text(field_text(op, "folder"));
      if (const LJ* off = op.find("off"); off != nullptr && off->yes) line += " off";
      if (!field_text(op, "when").empty()) line += " when " + field_text(op, "when");
      line += " {\n";
      if (const LJ* acts = op.find("actions")) {
        for (const LJ& x : acts->items) line += x.text + "\n";
      }
      made = parse_member(line + "}", why);
      if (!made) return fail("the trigger doesn't read as Molten: " + why);
    }
    Decl* owner_decl = owner->decl;
    size_t at = owner_decl->members.size();
    if (const LJ* i = op.find("index"); i != nullptr && i->kind == LJ::Num) at = std::min(size_t(std::strtoll(i->text.c_str(), nullptr, 10)), at);
    Decl* raw = made.get();
    owner_decl->members.insert(owner_decl->members.begin() + long(at), std::move(made));
    e.inverse = ljo({{"op", ljs("remove-trigger")}, {"trigger", ljs(new_id(owner_decl, raw))}});
    return;
  }
  if (name == "remove-trigger") {
    Node* n = find("trigger");
    if (n == nullptr) return;
    if (n->type != "on") return fail(n->id + " isn't a trigger: remove-trigger takes an `on`");
    const size_t at = index_of(*n);
    DeclP held = std::move(n->owner->members[at]);
    n->owner->members.erase(n->owner->members.begin() + long(at));
    e.inverse = ljo({{"op", ljs("add-trigger")}, {"owner", ljs(n->owner->name)}, {"index", ljn(long(at))}, {"text", ljs(member_text(held))}});
    return;
  }
  if (name == "set-trigger") {
    Node* n = find("trigger");
    if (n == nullptr) return;
    if (n->type != "on") return fail(n->id + " isn't a trigger");
    Decl& d = *n->decl;
    std::vector<std::pair<std::string, LJ>> old{{"op", ljs("set-trigger")}};
    for (const auto& [f, v] : op.fields) {
      if (f == "op" || f == "trigger") continue;
      if (f == "name" || f == "folder") {
        std::string& slot = f == "name" ? d.trigger_name : d.trigger_folder;
        old.emplace_back(f, quoted_or_null(slot));
        slot = v.kind == LJ::Null ? "" : quote_text(v.text);
      } else if (f == "off") {
        old.emplace_back(f, ljb(d.trigger_off));
        d.trigger_off = v.yes;
      } else {
        return fail("set-trigger sets \"name\", \"folder\" and \"off\"");
      }
    }
    old.insert(old.begin() + 1, {"trigger", ljs(new_id(n->owner, &d))});
    e.inverse = ljo(old);
    return;
  }
  if (name == "add-condition" || name == "set-condition" || name == "remove-condition") {
    Node* n = find("trigger");
    if (n == nullptr) return;
    if (n->type != "on" && n->type != "rule") return fail(n->id + " has no `when`: a condition goes on a trigger or a rule");
    Decl& d = *n->decl;
    const LJ old = d.cond ? ljs(format_expr(*d.cond)) : LJ{};
    std::string text = field_text(op, "when");
    if (name == "add-condition") {
      if (text.empty()) return fail("add-condition takes \"when\": the condition, as Molten");
      if (d.cond) text = format_expr(*d.cond) + " and (" + text + ")";
    } else if (name == "remove-condition") {
      if (!d.cond) return fail(n->id + " has no condition to remove");
      text.clear();
    }
    if (text.empty()) {
      d.cond.reset();
    } else {
      std::string why;
      ExprP c = parse_cond(text, why);
      if (!c) return fail("the condition doesn't read as Molten: " + why);
      d.cond = std::move(c);
    }
    e.inverse = ljo({{"op", ljs("set-condition")}, {"trigger", ljs(n->id)}, {"when", old}});
    return;
  }
  if (name == "add-action" || name == "remove-action") {
    Node* n = find(op.find("trigger") != nullptr ? "trigger" : "node");
    if (n == nullptr) return;
    if (n->type != "on" && n->type != "rule" && n->type != "action") return fail(n->id + " has no body: actions go in a trigger, a rule or an action");
    Block& body = *body_of(*n->decl);
    const LJ* i = op.find("index");
    if (name == "add-action") {
      std::string why;
      StmtP s = parse_stmt(field_text(op, "action"), why);
      if (!s) return fail("\"action\" is one statement, as Molten: " + why);
      size_t at = body.stmts.size();
      if (i != nullptr && i->kind == LJ::Num) at = std::min(size_t(std::strtoll(i->text.c_str(), nullptr, 10)), at);
      body.stmts.insert(body.stmts.begin() + long(at), std::move(s));
      e.inverse = ljo({{"op", ljs("remove-action")}, {"node", ljs(n->id)}, {"index", ljn(long(at))}});
    } else {
      if (i == nullptr || i->kind != LJ::Num) return fail("remove-action takes \"index\": which statement, from 0");
      const size_t at = size_t(std::strtoll(i->text.c_str(), nullptr, 10));
      if (at >= body.stmts.size()) return fail(n->id + " has " + std::to_string(body.stmts.size()) + " statements");
      StmtP held = std::move(body.stmts[at]);
      body.stmts.erase(body.stmts.begin() + long(at));
      e.inverse = ljo({{"op", ljs("add-action")}, {"node", ljs(n->id)}, {"index", ljn(long(at))}, {"action", ljs(stmt_text(held))}});
    }
    return;
  }
  if (name == "set-argument") {
    Node* n = find(op.find("trigger") != nullptr ? "trigger" : "node");
    if (n == nullptr) return;
    const LJ* value = op.find("value");
    if (value == nullptr || value->kind != LJ::Str) return fail("set-argument takes \"value\", as Molten text (a region's name for a region event)");
    const LJ* i = op.find("index");
    if (i == nullptr) {
      // The event's own argument: a region event's region, or the name an event's value is bound to.
      Decl& d = *n->decl;
      if (n->type != "on") return fail("set-argument with no \"index\" sets a trigger's event argument");
      std::string old;
      if (!d.region.empty()) {
        old = unquote(d.region);
        d.region = quote_text(value->text);
      } else if (d.params.size() == 1) {
        old = d.params[0].name;
        d.params[0].name = value->text;
      } else {
        return fail(n->id + "'s event has no argument");
      }
      e.inverse = ljo({{"op", ljs("set-argument")}, {"trigger", ljs(new_id(n->owner, &d))}, {"value", ljs(old)}});
      return;
    }
    // An action's argument: a field of a send or spawn, or the value of an assignment ("value").
    Block& body = n->decl->body;
    const size_t at = size_t(std::strtoll(i->text.c_str(), nullptr, 10));
    if (i->kind != LJ::Num || at >= body.stmts.size()) return fail("\"index\" is a statement of " + n->id + ", from 0");
    Stmt& s = *body.stmts[at];
    const std::string arg = field_text(op, "arg");
    std::string why;
    ExprP v = parse_cond(value->text, why);
    if (!v) return fail("\"value\" doesn't read as Molten: " + why);
    std::string old;
    if (s.kind == SK::Assign && (arg.empty() || arg == "value")) {
      old = format_expr(*s.b);
      s.b = std::move(v);
    } else if (s.kind == SK::Send || s.kind == SK::Spawn) {
      auto f = std::find_if(s.fields.begin(), s.fields.end(), [&](const FieldInit& x) { return x.name == arg; });
      if (f == s.fields.end() || !f->value) return fail("statement " + std::to_string(at) + " sets no `" + arg + "`");
      old = format_expr(*f->value);
      f->value = std::move(v);
    } else {
      return fail("statement " + std::to_string(at) + " is no assignment, send or spawn");
    }
    std::vector<std::pair<std::string, LJ>> inv{{"op", ljs("set-argument")}, {"node", ljs(n->id)}, {"index", ljn(long(at))}};
    if (!arg.empty()) inv.emplace_back("arg", ljs(arg));
    inv.emplace_back("value", ljs(old));
    e.inverse = ljo(inv);
    return;
  }
  if (name == "connect" || name == "disconnect") {
    Node* from = find("from");
    if (from == nullptr) return;
    Node* to = find("to");
    if (to == nullptr) return;
    const std::string type = field_text(op, "type");
    if (from->type != "on" && from->type != "rule" && from->type != "action") return fail(from->id + " has no body to connect from: it's a " + from->type);
    std::string action;
    if (type == "spawn") {
      if (to->type != "kind") return fail("a spawn goes to a kind, and " + to->id + " is a " + to->type);
      std::string fields;
      if (const LJ* fs_ = op.find("fields")) {
        for (const auto& [f, v] : fs_->fields) fields += (fields.empty() ? "" : ", ") + f + ": " + (v.kind == LJ::Str ? v.text : write_lj(v));
      }
      action = "spawn " + to->decl->name + " { " + fields + " }";
      if (fields.empty()) action = "spawn " + to->decl->name + " {}";
    } else if (type == "transition") {
      const Expr* cond = to->decl->cond.get();
      if (cond == nullptr || cond->kind != EK::Binary || cond->text != "==" || cond->kids.size() != 2 || cond->kids[0]->kind != EK::Name || cond->kids[1]->kind != EK::Name)
        return fail(to->id + " doesn't run `when VAR == VALUE`, so there's no write a transition to it could be");
      action = cond->kids[0]->text + " = " + cond->kids[1]->text;
    } else {
      return fail(name + " takes \"type\": transition or spawn");
    }
    Block& body = from->decl->body;
    if (name == "connect") {
      std::string why;
      StmtP s = parse_stmt(action, why);
      if (!s) return fail("the connection doesn't read as Molten: " + why);
      body.stmts.push_back(std::move(s));
      e.inverse = ljo({{"op", ljs("remove-action")}, {"node", ljs(from->id)}, {"index", ljn(long(body.stmts.size() - 1))}});
      return;
    }
    // disconnect: the last statement that is the connection.
    for (size_t i = body.stmts.size(); i-- > 0;) {
      StmtP& s = body.stmts[i];
      const bool hit = type == "spawn" ? (s->kind == SK::Spawn && s->name == to->decl->name) : (s->kind == SK::Assign && stmt_text(s) == action);
      if (!hit) continue;
      StmtP held = std::move(s);
      body.stmts.erase(body.stmts.begin() + long(i));
      e.inverse = ljo({{"op", ljs("add-action")}, {"node", ljs(from->id)}, {"index", ljn(long(i))}, {"action", ljs(stmt_text(held))}});
      return;
    }
    return fail(from->id + " has no " + type + " to " + to->id);
  }
  e.code = Code::MOL0808;
  fail("the source ops are add-trigger, remove-trigger, set-trigger, add-condition, set-condition, remove-condition, add-action, remove-action, set-argument, connect and disconnect; \"" + name + "\" isn't one");
}

int edit_answer(bool ok, bool changed, const std::string& file, const LJ& op, const LJ& inverse, const Items& diagnostics, bool json, const std::string& also = "") {
  if (json) {
    std::string out = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"changed\":" + (changed ? "true" : "false") + ",\"file\":" + q(file) + ",\"op\":" + (op.kind == LJ::Null ? "null" : write_lj(op)) +
                      ",\"inverse\":" + (ok ? write_lj(inverse) : "null") + ",\"files\":[" + (ok ? q(file) + (also.empty() ? "" : "," + q(also)) : "") + "],\"diagnostics\":[";
    for (size_t i = 0; i < diagnostics.size(); i += 1) out += (i > 0 ? ",\n" : "\n") + diagnostic_json(diagnostics[i].first, diagnostics[i].second, "error");
    std::fputs((out + "]}\n").c_str(), stdout);
  } else {
    for (const auto& item : diagnostics) print_diagnostic(item.first, item.second);
    if (ok) std::printf("%s: %s\n  undo: %s\n", file.c_str(), write_lj(op).c_str(), write_lj(inverse).c_str());
    else std::printf("%s is as it was\n", file.c_str());
  }
  return ok ? 0 : 1;
}

}  // namespace

int run_edit(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.plain.size() != 2) return usage("edit takes ENTRY and one op as JSON (or @FILE, or - for stdin): molten edit game.mol '{\"op\":\"add-trigger\",...}'", a.json);
  const std::string entry = a.plain[0];
  std::string op_text = a.plain[1];
  if (op_text.size() > 1 && op_text[0] == '@') op_text = read_file(op_text.substr(1));
  if (op_text == "-") {
    std::stringstream in;
    in << std::cin.rdbuf();
    op_text = in.str();
  }
  LJ op;
  std::string why;
  auto refuse = [&](Code code, const std::string& where, const std::string& message) {
    Items items{{Diagnostic{code, Span{0, 1, 1, 1, 1}, message}, where}};
    return edit_answer(false, false, where, op, LJ{}, items, a.json);
  };
  if (!parse_lj(op_text, op, why) || op.kind != LJ::Obj) return refuse(Code::MOL0808, entry, "the op isn't a JSON object: " + why);
  // A level op goes to the game's level, as `molten level edit` takes it.
  static const std::set<std::string> level_ops = {"place", "move", "delete", "set-field", "set-spawn", "region", "layer", "paint", "upgrade", "pin", "lock", "unlock", "bake", "put", "seed"};
  Game g;
  load(entry, g);
  if (!g.loaded) return report(g.problems, a.json, "error", false);
  // The object editor's ops (M21, tables.cpp) name a kind; a set-field with no "key" or "id" is one of them.
  const bool table = is_table_op(op);
  // A table set-field (a kind, no key) and a level one (a placed thing's key, or a generator's id) can't be mixed up:
  // a level-only word with no key is refused with what to send, never taken as a source edit of a field by that name.
  if (table && field_text(op, "op") == "set-field") {
    if (op.find("keep") != nullptr) return refuse(Code::MOL0808, entry, "\"keep\" is a level set-field's, for a placed thing's parent: name the thing with \"key\"");
    static const std::set<std::string> placed = {"rot", "scale", "parent", "at", "owner", "locked", "spawn", "from"};
    const std::string f = field_text(op, "field"), kind = field_text(op, "kind");
    if (placed.count(f) != 0) {
      bool has = false;
      for (Module* m : modules_of(g.project)) {
        for (const DeclP& d : m->decls) {
          for (const Decl* k = d.get(); k != nullptr && (k->kind == DK::Kind || k->kind == DK::State) && !has; k = k->base_decl) {
            if (d->name != kind) break;
            for (const DeclP& x : k->members) {
              if (x->name == f && (x->kind == DK::In || x->kind == DK::Var || x->kind == DK::Let || x->kind == DK::Key)) has = true;
            }
          }
        }
      }
      if (!has) return refuse(Code::MOL0808, entry, kind + " has no field " + f + ": a placed thing's " + f + " is a level set-field, with its \"key\" (or a generator's \"id\")");
    }
  }
  if (!table && level_ops.count(field_text(op, "op")) != 0) {
    if (g.project.level_path.empty()) return refuse(Code::MOL0805, entry, "the game has no `level` line, so there's no level for a " + field_text(op, "op") + " op");
    return level_edit(a, g.project.level_path, op_text);
  }
  // Which file: the one holding what the op names.
  std::vector<Module*> mods = modules_of(g.project);
  std::vector<Node> all = nodes_of(mods);
  Module* home = nullptr;
  if (table) {
    std::string why_not;
    home = table_op_module(g.project, op, why_not);
    if (home == nullptr) return refuse(Code::MOL0808, entry, why_not);
  } else {
    std::string named;
    for (const char* f : {"trigger", "node", "from", "owner"}) {
      if (named.empty()) named = field_text(op, f);
    }
    const Node* at = node_named(all, named);
    if (at == nullptr) return refuse(Code::MOL0808, entry, named.empty() ? "the op names nothing: a trigger, node, from or owner" : "there's no " + named + ": `molten graph` lists the ids");
    home = at->module;
  }
  const std::string file = g.project.files[size_t(home->file)].path;
  if (g.project.files[size_t(home->file)].external) return refuse(Code::MOL0808, file, file + " is a used module, not the game's own: edit it in its own project");
  bool read = false;
  const std::string before = read_file(file, &read);
  Diagnostics quiet;
  auto fresh = read ? parse_module(before, home->file, quiet) : nullptr;
  if (!fresh) return refuse(Code::MOL0808, file, "can't read " + file);
  if (format_module(*fresh) != before) return refuse(Code::MOL0808, file, file + " isn't in molten fmt's one form: run `molten fmt --write " + file + "` first, so an edit changes only what it says");
  std::vector<Module*> one{fresh.get()};
  std::vector<Node> nodes = nodes_of(one);
  SourceEdit e;
  std::string level_text;  // A rename of a kind the level places: the level's new text.
  if (table) {
    e.error = apply_table_op(*fresh, op, e.inverse, g.project.level_path, level_text);
  } else {
    apply_source(*fresh, nodes, op, e);
  }
  if (!e.error.empty()) return refuse(e.code, file, e.error);
  const std::string next = format_module(*fresh);
  // Checked as it would be written: only a problem the game didn't have refuses it.
  std::multiset<std::string> had;
  for (const auto& item : g.problems) had.insert(key_of(item));
  const std::vector<std::string> plays = table ? section_plays(g.project) : std::vector<std::string>{};
  for (const auto& item : section_problems(entry, plays)) had.insert(key_of(item));
  std::map<std::string, std::string> texts{{fs::absolute(file).lexically_normal().string(), next}};
  if (!level_text.empty()) texts[fs::absolute(g.project.level_path).lexically_normal().string()] = level_text;
  set_source_overlay(&texts);
  Game after;
  load(entry, after);
  if (after.loaded) {
    for (auto& item : section_problems(entry, plays)) after.problems.push_back(item);
  }
  set_source_overlay(nullptr);
  Items fresh_problems;
  for (const auto& item : after.problems) {
    auto it = had.find(key_of(item));
    if (it != had.end()) had.erase(it);
    else fresh_problems.push_back(item);
  }
  if (!after.loaded || !fresh_problems.empty()) return edit_answer(false, false, file, op, LJ{}, fresh_problems.empty() ? after.problems : fresh_problems, a.json);
  const bool changed = next != before || !level_text.empty();
  if (!level_text.empty() && !write_beside_file(g.project.level_path, level_text)) return refuse(Code::MOL0603, g.project.level_path, "couldn't write " + g.project.level_path + ", so it's as it was");
  if (next != before && !write_beside_file(file, next)) return refuse(Code::MOL0603, file, "couldn't write " + file + ", so it's as it was");
  return edit_answer(true, changed, file, op, e.inverse, {}, a.json, level_text.empty() ? "" : g.project.level_path);
}

}  // namespace molten
