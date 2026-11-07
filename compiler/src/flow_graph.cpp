// The logic graph's model: flow_graph.hpp.
#include "flow_graph.hpp"

#include <set>

#include "json.hpp"
#include "tools.hpp"

namespace molten {

namespace {

std::string unquote(const std::string& s) { return s.size() >= 2 && s.front() == '"' ? s.substr(1, s.size() - 2) : s; }
std::string q(const std::string& s) { return json_string(s); }

void walk_block(const Block& b, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr) {
  std::vector<Stmt*> list;
  for (const StmtP& s : b.stmts) list.push_back(s.get());
  flow_walk_stmts(list, on_stmt, on_expr);
}

}  // namespace

void flow_walk_expr(const Expr& e, const std::function<void(const Expr&)>& on_expr) {
  on_expr(e);
  for (const ExprP& k : e.kids) flow_walk_expr(*k, on_expr);
  for (const ExprP& k : e.parts) flow_walk_expr(*k, on_expr);
}

void flow_walk_stmts(const std::vector<Stmt*>& stmts, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr) {
  for (const Stmt* s : stmts) {
    on_stmt(*s);
    if (s->a) flow_walk_expr(*s->a, on_expr);
    if (s->b) flow_walk_expr(*s->b, on_expr);
    for (const FieldInit& f : s->fields) {
      if (f.value) flow_walk_expr(*f.value, on_expr);
    }
    walk_block(s->then_block, on_stmt, on_expr);
    walk_block(s->else_block, on_stmt, on_expr);
  }
}

void flow_walk_node(const Decl& d, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr) {
  if (d.cond) flow_walk_expr(*d.cond, on_expr);
  if (d.moved_cond != nullptr) flow_walk_expr(*d.moved_cond, on_expr);
  if (d.every) flow_walk_expr(*d.every, on_expr);
  if (d.aside && !d.moved.empty()) flow_walk_stmts(d.moved, on_stmt, on_expr);
  else walk_block(d.body, on_stmt, on_expr);
}

std::string flow_base_id(const Decl& d, const Decl* owner) {
  if (owner == nullptr) return d.name;
  if (d.kind == DK::Rule) return owner->name + ".rule." + d.name;
  if (d.kind == DK::Action) return owner->name + ".action." + d.name;
  std::string id = owner->name + ".on." + d.name + (d.region.empty() ? "" : "(" + unquote(d.region) + ")");
  return id + (d.trigger_name.empty() ? "" : " " + d.trigger_name);
}

// Every node of these modules, in file order, each with its id. A second node with the same id gets #2, and so on.
std::vector<FlowNode> flow_nodes(const std::vector<Module*>& modules) {
  std::vector<FlowNode> out;
  std::map<std::string, int> seen;
  auto add = [&](FlowNode n) {
    int& count = seen[n.id];
    count += 1;
    if (count > 1) n.id += "#" + std::to_string(count);
    out.push_back(std::move(n));
  };
  for (Module* m : modules) {
    for (const DeclP& d : m->decls) {
      if (d->hidden || (d->kind != DK::Kind && d->kind != DK::State && d->kind != DK::Screen)) continue;
      add({flow_base_id(*d, nullptr), d->kind == DK::Kind ? "kind" : d->kind == DK::State ? "state" : "flow", d->name, d.get(), nullptr, m});
      for (const DeclP& x : d->members) {
        if (x->hidden || (x->kind != DK::Rule && x->kind != DK::On && x->kind != DK::Action)) continue;
        add({flow_base_id(*x, d.get()), x->kind == DK::Rule ? "rule" : x->kind == DK::On ? "on" : "action", x->name, x.get(), d.get(), m});
      }
    }
  }
  return out;
}

std::string flow_edge_id(const std::string& from, const std::string& type, const std::string& to, const std::string& label) {
  return from + " -[" + type + (label.empty() ? "" : " " + label) + "]-> " + to;
}

int FlowGraph::node(const Decl* d) const {
  auto i = id_of.find(d);
  if (i == id_of.end()) return -1;
  auto n = node_at.find(i->second);
  return n == node_at.end() ? -1 : n->second;
}

int FlowGraph::edge(const std::string& id) const {
  auto e = edge_at.find(id);
  return e == edge_at.end() ? -1 : e->second;
}

FlowGraph flow_graph(Project& project) {
  FlowGraph g;
  std::vector<Module*> mods;
  for (auto& m : project.modules) mods.push_back(m.get());
  g.nodes = flow_nodes(mods);
  for (const FlowNode& n : g.nodes) g.id_of[n.decl] = n.id;
  std::set<std::string> seen;
  auto edge = [&](const std::string& from, const std::string& to, const std::string& type, const std::string& field, const std::string& value, const std::string& event, const std::string& extra) {
    const std::string label = !event.empty() ? event : field + (value.empty() ? "" : "=" + value);
    FlowEdge e{flow_edge_id(from, type, to, label), from, to, type, field, value, event, extra};
    if (seen.insert(e.id).second) g.edges.push_back(std::move(e));
  };
  // Who writes which var with which enum value, for transitions.
  struct Write {
    std::string from;
    const Decl* var;
    std::string value;
  };
  std::vector<Write> writes;
  for (size_t i = 0; i < g.nodes.size(); i += 1) {
    const FlowNode& n = g.nodes[i];
    if (n.type == "on" && n.decl->aside) {
      for (size_t k = 0; k < n.decl->moved.size(); k += 1) g.moved[n.decl->moved[k]] = {int(i), k == 0};
    }
    if (n.owner == nullptr && n.type != "flow") continue;
    const std::string from = n.id;
    flow_walk_node(
        *n.decl,
        [&](const Stmt& s) {
          if (s.kind == SK::Assign && s.a && s.a->decl != nullptr && s.a->decl->kind == DK::Var && s.a->decl->owner != nullptr && g.id_of.count(s.a->decl->owner)) {
            edge(from, g.id_of[s.a->decl->owner], "writes", s.a->decl->name, "", "", ",\"field\":" + q(s.a->decl->name));
            if (s.b && s.b->kind == EK::Name) writes.push_back({from, s.a->decl, s.b->text});
          }
          if (s.kind == SK::Spawn && s.event != nullptr && g.id_of.count(s.event)) edge(from, g.id_of[s.event], "spawns", "", "", "", "");
          if (s.kind == SK::Send) {
            for (const FlowNode& to : g.nodes) {
              if (to.type == "on" && to.decl->name == s.name && to.decl->region.empty()) edge(from, to.id, "sends", "", "", s.name, ",\"event\":" + q(s.name));
            }
          }
        },
        [&](const Expr& e) {
          if (e.decl == nullptr || e.decl->owner == nullptr || !g.id_of.count(e.decl->owner)) return;
          if (e.decl->kind != DK::Var && e.decl->kind != DK::Let && e.decl->kind != DK::In && e.decl->kind != DK::Key) return;
          edge(from, g.id_of[e.decl->owner], "reads", e.decl->name, "", "", ",\"field\":" + q(e.decl->name));
        });
  }
  // A transition: a node writes VAR = VALUE, and another runs when VAR == VALUE.
  for (const FlowNode& to : g.nodes) {
    const Expr* cond = to.decl->cond ? to.decl->cond.get() : to.decl->moved_cond;
    if (cond == nullptr || cond->kind != EK::Binary || cond->text != "==" || cond->kids.size() != 2) continue;
    const Expr* var = cond->kids[0].get();
    const Expr* value = cond->kids[1].get();
    if (var->decl == nullptr) std::swap(var, value);
    if (var->decl == nullptr || value->kind != EK::Name) continue;
    for (const Write& w : writes) {
      if (w.var == var->decl && w.value == value->text && w.from != to.id) edge(w.from, to.id, "transition", var->decl->name, value->text, "", ",\"field\":" + q(var->decl->name) + ",\"value\":" + q(value->text));
    }
  }
  // M21: a derived kind to its base, and a field whose value names a kind (a tech tree's requires) to that kind.
  std::map<std::string, std::string> kind_ids;
  for (const FlowNode& n : g.nodes) {
    if (n.owner == nullptr && n.type != "flow") kind_ids[n.decl->name] = n.id;
  }
  for (const FlowNode& n : g.nodes) {
    if (n.owner != nullptr || n.type == "flow") continue;
    if (n.decl->base_decl != nullptr && g.id_of.count(n.decl->base_decl)) edge(n.id, g.id_of[n.decl->base_decl], "from", "", "", "", "");
    for (const DeclP& m : n.decl->members) {
      if (m->hidden || (m->kind != DK::Var && m->kind != DK::Let) || !m->value) continue;
      const Expr* v = m->value.get();
      while (v->kind == EK::Paren) v = v->kids[0].get();
      if (v->kind == EK::Name && v->ref == Ref::Enum && kind_ids.count(v->text) && kind_ids[v->text] != n.id) edge(n.id, kind_ids[v->text], "refers", m->name, "", "", ",\"field\":" + q(m->name));
    }
  }
  std::string all = "molten-graph@1\n";
  for (size_t i = 0; i < g.nodes.size(); i += 1) g.node_at[g.nodes[i].id] = int(i), all += g.nodes[i].id + "\t" + g.nodes[i].type + "\n";
  for (size_t i = 0; i < g.edges.size(); i += 1) g.edge_at[g.edges[i].id] = int(i), all += g.edges[i].id + "\n";
  g.revision = sha256(all);
  return g;
}

}  // namespace molten
