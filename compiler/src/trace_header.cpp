// A play build's Flow trace (E5, keel-flow-trace@1): molten_trace.hpp, the recorder its rules report to, and
// molten_trace_link.hpp, its graph's ids and the C calls the desktop host makes. compiler/docs/flow-trace.md is the contract.
#include <set>
#include <string>

#include "flow_graph.hpp"
#include "format.hpp"
#include "json.hpp"
#include "lower_cpp.hpp"

namespace molten {

const char* const kTraceHeader = R"TRACE(// molten_trace.hpp: a play build's Flow trace (keel-flow-trace@1). Written by molten build --play. Do not edit.
// Off until the desktop host's `trace on` (editor_trace.hpp). Each hook in the rules is one test of mol_trace::on; on, a hook
// reads the game and writes only here, so the game plays the same either way. compiler/docs/flow-trace.md says what a
// sample holds and what bounds it.
#pragma once
#include <cstdint>
#include <deque>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mol {
template <class T> void to_json(std::string& out, const T& x);
}

namespace mol_trace {

inline bool on = false;

// What a sample keeps, and how many wait for a poll. Every check, run and edge is counted whatever these say.
struct Limits {
  int samples = 240;  // samples held between polls: past it the oldest go, counted as dropped
  int rows = 16;      // objects listed per node per sample
  int values = 256;   // edge values per sample
  int events = 64;    // events per sample
  bool reads = true;  // read values at all
};

// A row, as the Scene's `objects` names it: KIND#KEY, KIND@ROW for a kind with no key, or a state's name.
struct Obj {
  std::string id, kind, key = "null";  // key: its JSON
  long long row = 0;
};

template <class T> inline void json(std::string& out, const T& v) {
  if constexpr (std::is_same_v<T, std::vector<bool>::reference>) mol::to_json(out, bool(v));
  else mol::to_json(out, v);
}
inline std::string bare(const std::string& v) { return v.size() >= 2 && v.front() == '"' ? v.substr(1, v.size() - 2) : v; }
template <class K> inline Obj keyed(const char* kind, const K& key, size_t row) {
  Obj o;
  o.key.clear();
  json(o.key, key);
  o.id = std::string(kind) + "#" + bare(o.key), o.kind = kind, o.row = (long long)row;
  return o;
}
inline Obj at(const char* kind, size_t row) { return {std::string(kind) + "@" + std::to_string(row), kind, "null", (long long)row}; }
inline Obj state(const char* name) { return {name, name, "null", 0}; }

enum class What : uint8_t { read, write, transition, send, spawn };
struct Value {
  int edge = 0, object = -1;
  What what = What::read;
  bool keep = true, has_was = false, same = false;
  std::string value, was;
};
struct Event {
  int node = 0, object = -1;
  std::string value;  // Empty when the event carries none here: a region's enter or leave.
};
struct NodeRuns {
  int node = 0;
  uint32_t checks = 0, runs = 0, more = 0;
  std::vector<int> objects;
};
struct Sample {
  uint64_t seq = 0;
  long long frame = 0, tick = 0, from = 0;
  bool stepped = false;  // A world step's; else what ran between steps (an action or a send the host called).
  std::vector<NodeRuns> nodes;
  std::vector<std::pair<int, uint32_t>> edges;
  std::vector<Value> values;
  std::vector<Event> events;
  std::vector<Obj> objects;
  uint32_t more_values = 0, more_events = 0;
};

// One per process: the host starts it on `trace on`, and stops it on `trace off`, a new world and exit.
struct Recorder {
  Limits limits;
  int nodes = 0, edges = 0;
  long long frame = 0, last_tick = 0;
  uint64_t seq = 0, dropped = 0;
  std::deque<Sample> ring;
  bool open = false;
  Sample cur;
  std::vector<int> node_slot, edge_slot;  // Where each node and edge is in cur, or -1.
  std::unordered_map<std::string, int> object_at;
  // The row being run: its node, its object, whether its condition has held, and what it read before it did.
  int node = -1, object = -1;
  bool ran = false;
  std::vector<int> row_edges;
  std::vector<Value> pending;
  std::string was;
  bool has_was = false;
};
inline Recorder rec;

inline void open_sample(bool stepped, long long from) {
  rec.cur = Sample{};
  rec.cur.frame = rec.frame, rec.cur.tick = from, rec.cur.from = from, rec.cur.stepped = stepped;
  rec.open = true;
  rec.node = -1;
}
inline void close_sample() {
  if (!rec.open) return;
  for (const NodeRuns& n : rec.cur.nodes) rec.node_slot[size_t(n.node)] = -1;
  for (const auto& e : rec.cur.edges) rec.edge_slot[size_t(e.first)] = -1;
  rec.object_at.clear();
  rec.cur.seq = ++rec.seq;
  rec.ring.push_back(std::move(rec.cur));
  while (int(rec.ring.size()) > rec.limits.samples) rec.ring.pop_front(), rec.dropped += 1;
  rec.cur = Sample{};
  rec.open = false, rec.node = -1, rec.pending.clear();
}
inline void ensure() {
  if (!rec.open) open_sample(false, rec.last_tick);
}
// A world step: it's one sample, with what the host handed in just before it (one_frame's inputs).
inline void begin(long long tick) {
  if (!rec.open || rec.cur.stepped) close_sample(), open_sample(true, tick);
  rec.frame += 1;
  rec.cur.frame = rec.frame, rec.cur.from = tick, rec.cur.stepped = true;
}
inline void end(long long tick) {
  if (!rec.open) return;
  rec.cur.tick = tick, rec.last_tick = tick;
  close_sample();
}
struct Step {
  int64_t& tick;
  explicit Step(int64_t& t) : tick(t) {
    if (on) begin((long long)t);
  }
  ~Step() {
    if (on) end((long long)tick);
  }
};

inline NodeRuns& node_of(int node) {
  int& slot = rec.node_slot[size_t(node)];
  if (slot < 0) slot = int(rec.cur.nodes.size()), rec.cur.nodes.push_back({node, 0, 0, 0, {}});
  return rec.cur.nodes[size_t(slot)];
}
inline void count_edge(int edge) {
  int& slot = rec.edge_slot[size_t(edge)];
  if (slot < 0) slot = int(rec.cur.edges.size()), rec.cur.edges.push_back({edge, 0});
  rec.cur.edges[size_t(slot)].second += 1;
}
inline bool room() { return int(rec.cur.values.size()) < rec.limits.values; }
inline int intern(Obj o) {
  auto [it, fresh] = rec.object_at.emplace(o.id, int(rec.cur.objects.size()));
  if (fresh) rec.cur.objects.push_back(std::move(o));
  return it->second;
}
inline void keep(Value&& v) {
  if (v.keep && room()) rec.cur.values.push_back(std::move(v));
  else rec.cur.more_values += 1;
}

// A row is checked: its condition is next. The object is named only while there's room to list it.
template <class F> inline void row(int node, F&& id) {
  ensure();
  NodeRuns& n = node_of(node);
  n.checks += 1;
  rec.node = node, rec.ran = false, rec.has_was = false;
  rec.row_edges.clear(), rec.pending.clear();
  rec.object = int(n.objects.size()) < rec.limits.rows || room() ? intern(id()) : -1;
}
// Its condition held: it runs, and what it read to get here counts.
inline void ran() {
  if (rec.node < 0) return;
  NodeRuns& n = node_of(rec.node);
  n.runs += 1;
  if (rec.object >= 0 && int(n.objects.size()) < rec.limits.rows) n.objects.push_back(rec.object);
  else n.more += 1;
  rec.ran = true;
  for (Value& v : rec.pending) count_edge(v.edge), keep(std::move(v));
  rec.pending.clear();
}
template <class F> inline void run(int node, F&& id) {
  row(node, id);
  ran();
}
// An `on` runs for an event that reached its row; a region's has no value to show.
template <class F> inline void fire(int node, F&& id) {
  run(node, id);
  if (int(rec.cur.events.size()) >= rec.limits.events) return void(rec.cur.more_events += 1);
  if (rec.object < 0) rec.object = intern(id());
  rec.cur.events.push_back({node, rec.object, {}});
}
template <class F, class E> inline void fire(int node, F&& id, const E& event) {
  run(node, id);
  if (int(rec.cur.events.size()) >= rec.limits.events) return void(rec.cur.more_events += 1);
  if (rec.object < 0) rec.object = intern(id());
  Event e{node, rec.object, {}};
  json(e.value, event);
  rec.cur.events.push_back(std::move(e));
}

// A field read where the rules read it: once per edge per row, its value as the row read it.
template <class T> inline void note_read(int edge, const T& v) {
  for (int e : rec.row_edges) {
    if (e == edge) return;
  }
  rec.row_edges.push_back(edge);
  Value r;
  r.edge = edge, r.object = rec.object, r.what = What::read;
  r.keep = rec.object >= 0 && room();
  if (r.keep) json(r.value, v);
  if (rec.ran) count_edge(edge), keep(std::move(r));
  else rec.pending.push_back(std::move(r));
}
template <class T> inline T&& rd(int edge, T&& v) {
  if (on && rec.node >= 0 && rec.limits.reads) note_read(edge, v);
  return std::forward<T>(v);
}
// A write: the value before it, then the value it left, so a write of the same value shows as one.
template <class T> inline void before(const T& v) {
  rec.was.clear();
  rec.has_was = rec.node >= 0 && room();
  if (rec.has_was) json(rec.was, v);
}
template <class T> inline void put(int edge, What what, const T& v) {
  if (rec.node < 0) return;
  count_edge(edge);
  Value w;
  w.edge = edge, w.object = rec.object, w.what = what;
  w.keep = room();
  if (w.keep) json(w.value, v);
  if (what == What::write && rec.has_was && w.keep) w.has_was = true, w.same = w.value == rec.was, w.was = rec.was;
  if (what == What::write) rec.has_was = false;
  keep(std::move(w));
}
template <class T> inline void wrote(int edge, const T& v) { put(edge, What::write, v); }
template <class T> inline void moved(int edge, const T& v) { put(edge, What::transition, v); }
template <class T> inline void sent(int edge, const T& v) { put(edge, What::send, v); }
// A spawn: the edge runs; its row's values are the next `objects`'.
inline void flow(int edge) {
  if (rec.node < 0) return;
  count_edge(edge);
  Value s;
  s.edge = edge, s.object = rec.object, s.what = What::spawn, s.keep = room();
  keep(std::move(s));
}

inline void start(const Limits& limits, int nodes, int edges, long long frame, long long tick) {
  rec = Recorder{};
  rec.limits = limits, rec.nodes = nodes, rec.edges = edges, rec.frame = frame, rec.last_tick = tick;
  rec.node_slot.assign(size_t(nodes), -1);
  rec.edge_slot.assign(size_t(edges), -1);
  on = true;
}
inline void stop() {
  on = false;
  rec = Recorder{};
}

}  // namespace mol_trace
)TRACE";

namespace {

std::string q(const std::string& s) { return json_string(s); }
std::string unquote(const std::string& s) { return s.size() >= 2 && s.front() == '"' ? s.substr(1, s.size() - 2) : s; }

// What an edge carries: the field's type, a send's event, a spawn's kind.
std::string value_type(const FlowGraph& g, const FlowEdge& e) {
  if (e.type == "sends") return e.event;
  if (e.type == "spawns") return e.to;
  auto to = g.node_at.find(e.to);
  if (to == g.node_at.end() || e.field.empty()) return "";
  const Decl* owner = g.nodes[size_t(to->second)].decl;
  if (e.type == "transition") {
    const Expr* cond = owner->cond ? owner->cond.get() : owner->moved_cond;
    if (cond != nullptr && cond->kids.size() == 2) {
      const Expr* var = cond->kids[0]->decl != nullptr ? cond->kids[0].get() : cond->kids[1].get();
      if (var->decl != nullptr) owner = var->decl->owner;
    }
  }
  if (owner == nullptr) return "";
  for (const DeclP& m : owner->members) {
    if (m->name != e.field || (m->kind != DK::Var && m->kind != DK::Let && m->kind != DK::In && m->kind != DK::Key)) continue;
    if (m->type) return format_type(*m->type);
    if (m->vtype != nullptr) return m->vtype->name;
  }
  return "";
}

std::string c_string(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

}  // namespace

std::string trace_link_cpp(const FlowGraph& g, const std::string& source, const std::set<int>& traced_nodes, const std::set<int>& traced_edges) {
  std::string nodes, edges, untraced_nodes, unobserved_edges;
  for (size_t i = 0; i < g.nodes.size(); i += 1) {
    const FlowNode& n = g.nodes[i];
    const bool on = n.type == "on";
    nodes += "    {" + c_string(n.id) + ", " + c_string(n.type) + ", " + c_string(on ? n.decl->name : "") + ", " + c_string(on && !n.decl->region.empty() ? unquote(n.decl->region) : "") + "},\n";
    if ((n.type == "rule" || n.type == "on" || n.type == "action") && !traced_nodes.count(int(i))) untraced_nodes += (untraced_nodes.empty() ? "" : ",") + q(n.id);
  }
  // `from` and `refers` say how the source is written, not what runs: they carry nothing at run time, so the trace's table
  // stops before them (flow_graph adds them last), and a kind written with `from` traces as its hand-written copy does.
  size_t traced = g.edges.size();
  while (traced > 0 && (g.edges[traced - 1].type == "from" || g.edges[traced - 1].type == "refers")) traced -= 1;
  for (size_t i = 0; i < traced; i += 1) {
    const FlowEdge& e = g.edges[i];
    edges += "    {" + c_string(e.id) + ", " + c_string(e.type) + ", " + c_string(value_type(g, e)) + "},\n";
    if (e.type != "from" && e.type != "refers" && !traced_edges.count(int(i))) unobserved_edges += (unobserved_edges.empty() ? "" : ",") + q(e.id);
  }
  const std::string graph = "{\"schema\":\"keel-flow-trace@1\",\"revision\":" + q(g.revision) + ",\"source\":" + q(source) + ",\"nodes\":" + std::to_string(g.nodes.size()) +
                            ",\"edges\":" + std::to_string(traced) + ",\"untracedNodes\":[" + untraced_nodes + "],\"unobservedEdges\":[" + unobserved_edges + "]}";
  std::string out =
      "// molten_trace_link.hpp: this play build's Flow trace graph, by `molten graph`'s ids, and the C calls the desktop host\n"
      "// makes for `trace` (editor_trace.hpp). Written by molten build --play. Do not edit. compiler/docs/flow-trace.md.\n"
      "#pragma once\n#include \"molten_trace.hpp\"\n\nnamespace mol_trace_link {\n\n"
      "struct NodeInfo {\n  const char *id, *type, *event, *region;\n};\nstruct EdgeInfo {\n  const char *id, *type, *value_type;\n};\n"
      "inline const NodeInfo kNodes[] = {\n" + nodes + "    {nullptr, nullptr, nullptr, nullptr}};\n"
      "inline const EdgeInfo kEdges[] = {\n" + edges + "    {nullptr, nullptr, nullptr}};\n"
      "inline constexpr int kNodeCount = " + std::to_string(g.nodes.size()) + ", kEdgeCount = " + std::to_string(traced) + ";\n"
      "inline const char* const kGraph = " + c_string(graph) + ";\n\n";
  out += R"LINK(inline std::string text(const char* s) { return mol::text_json(s); }
inline const char* what(mol_trace::What w) {
  switch (w) {
    case mol_trace::What::read: return "reads";
    case mol_trace::What::write: return "writes";
    case mol_trace::What::transition: return "transition";
    case mol_trace::What::send: return "sends";
    case mol_trace::What::spawn: return "spawns";
  }
  return "";
}

inline std::string sample_json(const mol_trace::Sample& s) {
  const auto object = [&](int o) { return o >= 0 && size_t(o) < s.objects.size() ? mol::text_json(s.objects[size_t(o)].id) : std::string("null"); };
  std::string out = "{\"seq\":" + std::to_string(s.seq) + ",\"frame\":" + std::to_string(s.frame) + ",\"tick\":" + std::to_string(s.tick) +
                    ",\"stepFrom\":" + std::to_string(s.from) + ",\"stepped\":" + (s.stepped ? "true" : "false") + ",\"nodes\":[";
  for (size_t i = 0; i < s.nodes.size(); i += 1) {
    const mol_trace::NodeRuns& n = s.nodes[i];
    out += std::string(i ? "," : "") + "{\"id\":" + text(kNodes[n.node].id) + ",\"type\":" + text(kNodes[n.node].type) + ",\"checks\":" + std::to_string(n.checks) +
           ",\"runs\":" + std::to_string(n.runs) + ",\"objects\":[";
    for (size_t k = 0; k < n.objects.size(); k += 1) out += (k ? "," : "") + object(n.objects[k]);
    out += "],\"moreObjects\":" + std::to_string(n.more) + "}";
  }
  out += "],\"edges\":[";
  for (size_t i = 0; i < s.edges.size(); i += 1) out += std::string(i ? "," : "") + "{\"id\":" + text(kEdges[s.edges[i].first].id) + ",\"type\":" + text(kEdges[s.edges[i].first].type) + ",\"count\":" + std::to_string(s.edges[i].second) + "}";
  out += "],\"values\":[";
  for (size_t i = 0; i < s.values.size(); i += 1) {
    const mol_trace::Value& v = s.values[i];
    out += std::string(i ? "," : "") + "{\"edge\":" + text(kEdges[v.edge].id) + ",\"type\":\"" + what(v.what) + "\",\"object\":" + object(v.object) + ",\"valueType\":" + text(kEdges[v.edge].value_type);
    if (v.what == mol_trace::What::spawn) out += ",\"known\":false,\"value\":null,\"why\":\"a spawn's starting values are not sampled: its row is in the next objects\"";
    else out += ",\"known\":true,\"value\":" + v.value;
    if (v.has_was) out += ",\"was\":" + v.was + ",\"same\":" + (v.same ? "true" : "false");
    out += "}";
  }
  out += "],\"events\":[";
  for (size_t i = 0; i < s.events.size(); i += 1) {
    const mol_trace::Event& e = s.events[i];
    const std::string region = kNodes[e.node].region;
    out += std::string(i ? "," : "") + "{\"node\":" + text(kNodes[e.node].id) + ",\"event\":" + text(kNodes[e.node].event) + ",\"region\":" + (region.empty() ? "null" : text(region.c_str())) +
           ",\"object\":" + object(e.object) + ",\"value\":" + (e.value.empty() ? "null" : e.value) + "}";
  }
  out += "],\"objects\":[";
  for (size_t i = 0; i < s.objects.size(); i += 1) {
    const mol_trace::Obj& o = s.objects[i];
    out += std::string(i ? "," : "") + "{\"id\":" + mol::text_json(o.id) + ",\"kind\":" + mol::text_json(o.kind) + ",\"key\":" + o.key + ",\"row\":" + std::to_string(o.row) + "}";
  }
  return out + "],\"more\":{\"values\":" + std::to_string(s.more_values) + ",\"events\":" + std::to_string(s.more_events) + "}}";
}

}  // namespace mol_trace_link

// The graph this build's trace names, and what it can't report: "" in a build with no trace (desktop_main.cpp's weak one).
extern "C" const char* keel_trace_graph() { return mol_trace_link::kGraph; }

// `trace on`'s options, as JSON: samples, rows, values, events (each within its hard bound) and reads.
extern "C" int keel_trace_start(const char* options, long long frame, long long tick, const char** said) {
  static std::string why;
  mol_trace::Limits l;
  const std::string text = options != nullptr ? options : "";
  if (!text.empty()) {
    mol::JsonReader reader(text);
    const mol::Json j = reader.value();
    if (reader.bad || j.kind != mol::Json::Obj) return *said = "the options aren't a JSON object", 0;
    const struct { const char* name; int* field; int most; } bounds[] = {{"samples", &l.samples, 3600}, {"rows", &l.rows, 1024}, {"values", &l.values, 8192}, {"events", &l.events, 2048}};
    for (const auto& f : j.fields) {
      bool known = f.first == "reads";
      if (known && f.second.kind != mol::Json::Bool) return *said = "reads is true or false", 0;
      if (known) l.reads = f.second.yes;
      for (const auto& b : bounds) {
        if (f.first != b.name) continue;
        known = true;
        const long long n = f.second.kind == mol::Json::Num ? f.second.whole() : -1;
        if (n < (f.first == "samples" ? 1 : 0) || n > b.most || f.second.text.find_first_of(".eE") != std::string::npos) {
          why = f.first + " is a whole number from " + (f.first == "samples" ? "1" : "0") + " to " + std::to_string(b.most);
          return *said = why.c_str(), 0;
        }
        *b.field = int(n);
      }
      if (!known) return why = "there's no option " + f.first + ": samples, rows, values, events and reads", *said = why.c_str(), 0;
    }
  }
  mol_trace::start(l, mol_trace_link::kNodeCount, mol_trace_link::kEdgeCount, frame, tick);
  static std::string limits;
  limits = "{\"samples\":" + std::to_string(l.samples) + ",\"rows\":" + std::to_string(l.rows) + ",\"values\":" + std::to_string(l.values) + ",\"events\":" + std::to_string(l.events) +
           ",\"reads\":" + (l.reads ? "true" : "false") + "}";
  *said = limits.c_str();
  return 1;
}

extern "C" void keel_trace_stop() { mol_trace::stop(); }

// The samples waiting, oldest first, up to `most`: each is taken once. `dropped` counts those that went unread since the
// last take; `waiting` is how many are left for the next.
extern "C" const char* keel_trace_take(int most) {
  static std::string out;
  if (mol_trace::rec.open && !mol_trace::rec.cur.stepped) mol_trace::close_sample();
  std::string list;
  int n = 0;
  uint64_t first = 0, last = 0;
  while (!mol_trace::rec.ring.empty() && n < most) {
    const mol_trace::Sample& s = mol_trace::rec.ring.front();
    if (n == 0) first = s.seq;
    last = s.seq;
    list += (n ? "," : "") + mol_trace_link::sample_json(s);
    mol_trace::rec.ring.pop_front();
    n += 1;
  }
  out = "{\"samples\":[" + list + "],\"dropped\":" + std::to_string(mol_trace::rec.dropped) + ",\"waiting\":" + std::to_string(mol_trace::rec.ring.size()) +
        ",\"firstSeq\":" + (n ? std::to_string(first) : "null") + ",\"lastSeq\":" + (n ? std::to_string(last) : "null") + ",\"seq\":" + std::to_string(mol_trace::rec.seq) + "}";
  mol_trace::rec.dropped = 0;
  return out.c_str();
}
)LINK";
  return out;
}

}  // namespace molten
