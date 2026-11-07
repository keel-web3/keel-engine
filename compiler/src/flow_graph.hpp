// The logic graph (M15) as one model: its nodes and edges, each with the id `molten graph` prints, and the graph's revision.
// `molten graph` writes it, and a play build's Flow trace (E5, keel-flow-trace@1) names the same nodes and edges, so an id the
// trace says is an id the graph has. Ids come from names only, so they hold across fmt and reordering.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ast.hpp"
#include "project.hpp"

namespace molten {

// A node: a kind, a state, a flow (screen), or a rule, on or action in one. Triggers are its `on` nodes.
struct FlowNode {
  std::string id, type, name;
  Decl* decl = nullptr;
  Decl* owner = nullptr;  // A member's kind, state or screen.
  Module* module = nullptr;
};

// An edge: reads, writes, spawns, sends, transition, from or refers. `field`, `value` and `event` are empty when it has none;
// `extra` is the rest of its JSON as `molten graph` writes it.
struct FlowEdge {
  std::string id, from, to, type, field, value, event, extra;
};

struct FlowGraph {
  std::vector<FlowNode> nodes;
  std::vector<FlowEdge> edges;
  std::map<const Decl*, std::string> id_of;
  std::map<std::string, int> node_at, edge_at;
  // A region `on`'s statements, which triggers.cpp moved into a hidden rule: each, to the `on` node they are, and whether
  // it's the first of them (where that `on` starts to run).
  std::map<const Stmt*, std::pair<int, bool>> moved;
  std::string revision;  // sha256 of every node's id and type and every edge's id, in order.

  int node(const Decl* d) const;
  int edge(const std::string& id) const;
};

std::string flow_base_id(const Decl& d, const Decl* owner);
std::vector<FlowNode> flow_nodes(const std::vector<Module*>& modules);
// An edge's id: FROM -[TYPE LABEL]-> TO, its label the field (and =VALUE of a transition) or a send's event.
std::string flow_edge_id(const std::string& from, const std::string& type, const std::string& to, const std::string& label);
FlowGraph flow_graph(Project& project);

// Each statement and expression under a node's body, its condition, and the region `on`s' moved ones included.
void flow_walk_expr(const Expr& e, const std::function<void(const Expr&)>& on_expr);
void flow_walk_stmts(const std::vector<Stmt*>& stmts, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr);
void flow_walk_node(const Decl& d, const std::function<void(const Stmt&)>& on_stmt, const std::function<void(const Expr&)>& on_expr);

}  // namespace molten
