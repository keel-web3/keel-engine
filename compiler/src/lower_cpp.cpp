#include "lower_cpp.hpp"
#include "ui_layer.hpp"
#include "weights.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <map>
#include <set>

#include "flow_graph.hpp"
#include "format.hpp"
#include "import.hpp"
#include "json.hpp"
#include "level.hpp"
#include "behaviours.hpp"
#include "tunables.hpp"
#include "types.hpp"
#include "vector_file.hpp"

namespace molten {


// A game with "deterministic": false in molten.json: `now` and `entropy()`, for its rules only. Every other number here is
// what it would be in a deterministic game. Only a header that reads them has this, so a deterministic build is unchanged.
const char* const kLiveCpp = R"LIVE(#ifndef MOLTEN_LIVE
#define MOLTEN_LIVE
// "deterministic": false. `now` is the wall clock, steady, in seconds since the run started; `entropy()` is 32 bits from
// the machine's own randomness. A replay of this game plays, and proves nothing.
#include <chrono>
#include <random>
namespace mol_live {
inline const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
inline double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(); }
inline uint32_t entropy() {
  static std::mt19937 bits{std::random_device{}()};
  return uint32_t(bits());
}
}  // namespace mol_live
#endif

)LIVE";

namespace {

// C++ operator binding, tighter is higher.
enum Prec { kTernary = 3, kOr = 4, kAnd = 5, kBitOr = 6, kBitXor = 7, kBitAnd = 8, kEq = 9, kCompare = 10, kShift = 11, kAdd = 12, kMul = 13, kUnary = 15, kPrimary = 16 };

struct Unsupported {
  std::string reason;
};

struct BadVector {
  std::string why;
};

std::string cpp_name(const std::string& name, bool in_rule) {
  static const std::set<std::string> taken = {
      "auto", "bool", "char", "class", "const", "default", "delete", "do", "double", "enum", "explicit", "extern", "float", "friend", "goto", "inline", "int", "long",
      "mutable", "namespace", "new", "operator", "private", "protected", "public", "register", "short", "signed", "sizeof", "static", "struct", "template", "this",
      "typedef", "typeid", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "while", "try", "catch", "throw", "switch", "case", "break", "continue",
      // The rest of C++20's keywords and alternative tokens: a Molten name may be any of them (`var requires: Tech`).
      "alignas", "alignof", "and", "and_eq", "asm", "bitand", "bitor", "char8_t", "char16_t", "char32_t", "compl", "concept", "consteval", "constexpr",
      "constinit", "const_cast", "co_await", "co_return", "co_yield", "decltype", "dynamic_cast", "else", "export", "false", "for", "if", "noexcept", "not",
      "not_eq", "nullptr", "or", "or_eq", "reinterpret_cast", "requires", "return", "static_assert", "static_cast", "thread_local", "true", "wchar_t",
      "xor", "xor_eq"};
  if (taken.count(name) != 0 || (in_rule && (name == "t" || name == "r"))) return name + "_";
  return name;
}

std::string namespace_of(const std::string& module) {
  std::string out;
  for (char c : module) {
    if (c == '.') {
      out += "::";
    } else {
      out += c;
    }
  }
  return out;
}

bool has_upper_start(const std::string& s) { return !s.empty() && s[0] >= 'A' && s[0] <= 'Z'; }

std::string wrap_if(bool needed, const std::string& text) { return needed ? "(" + text + ")" : text; }

struct FileFacts {
  uint64_t size = 0;
  uint64_t digest = 0;
};

std::string hex64(uint64_t value) {
  char text[17];
  std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(value));
  return text;
}

// A part from a file: its bytes are weighed here, or, when `molten import` made it ready, its class's outputs.
FileFacts file_facts(const Project& project, const Module& module, const Decl& part, std::vector<LowerProblem>& problems) {
  FileFacts out;
  std::string name = part.label.substr(1, part.label.size() - 2);
  std::string source = project.files[module.file].path;
  size_t slash = source.rfind('/');
  std::string path = slash == std::string::npos ? name : source.substr(0, slash + 1) + name;
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    problems.push_back({Code::MOL0603, part.span, "can't open " + name});
    return out;
  }
  // An imported file (a fresh FILE.import.json beside it) weighs what its import made for this build's class.
  if (import_facts(path, out.size, out.digest)) return out;
  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string bytes = buffer.str();
  uint64_t h = 0xcbf29ce484222325ull;
  for (unsigned char c : bytes) {
    h ^= c;
    h *= 0x100000001b3ull;
  }
  out.size = bytes.size();
  out.digest = h;
  return out;
}

class Lowering {
 public:
  Lowering(const Project& project, Module& module, const Reached& reached) : project_(project), module_(module), reached_(reached) {
    world_.ui = on_ui_layer(project_);
    for (const auto& m : project.modules) {
      for (const DeclP& d : m->decls) home_[d.get()] = m.get();
    }
  }

  LoweredCpp run() {
    std::string source = base_name(project_.files[module_.file].path);
    source_ = source;
    for (DeclP& d : module_.decls) {
      // A cut plays its own level (level.hpp's played_level): what its ROM places too.
      if (d.get() == project_.level_decl && !played_level(project_).empty()) world_.level = true, world_.level_text = played_level(project_), world_.level_path = project_.level_path, world_.level_regions = project_.built_regions;
    }
    // The editor's shapes: a level with some hands them to the app each frame; a play build takes them whatever its level
    // has, so one placed later shows after `level FILE`. There they're one views line and one Scene kind, `shape`, a row each.
    if (world_.level) {
      if (has_behaviours(project_)) world_.behaviour_schema = write_lj(behaviour_schema(project_, false));
      world_.level_shapes = shapes_level(world_.level_text) || (reached_.views != nullptr && play_shapes(project_));
      if (world_.level_shapes && reached_.views != nullptr && play_shapes(project_)) {
        reached_.views->lines.push_back({project_.level_decl, &module_, "draw", "shape", "shape"});
        world_.shape_line = int(reached_.views->lines.size()) - 1;
        reached_.views->kinds.push_back({project_.level_decl, &module_, "shape", "kind", ""});
      }
      // The catalog's generators likewise: one views line and one Scene kind, `gen`, a row each (terrain's first).
      // Transforms likewise (EU1): a play build takes a rot placed later, with no rebuild.
      world_.level_xform = xform_level(world_.level_text) || reached_.views != nullptr;
      world_.level_gens = gens_level(world_.level_text) || (reached_.views != nullptr && play_gens(project_));
      if (world_.level_gens && reached_.views != nullptr && play_gens(project_)) {
        reached_.views->lines.push_back({project_.level_decl, &module_, "draw", "gen", "gen"});
        world_.gen_line = int(reached_.views->lines.size()) - 1;
        reached_.views->kinds.push_back({project_.level_decl, &module_, "gen", "generator", ""});
      }
    }
    for (DeclP& d : module_.decls) {
      if (!kept(*d)) continue;
      if (d->kind == DK::Const) piece_const(*d);
      if (d->kind == DK::Fn) piece_fn(*d);
      if (d->kind == DK::TypeStruct && !d->stub) piece_type(*d);
      if (d->kind == DK::TypeEnum) piece_type(*d);
      if (d->kind == DK::Event && has_behaviours(project_)) piece_type(*d);
      if (d->kind == DK::Face) piece_face(*d);
    }
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Entry) piece_entry(*d);
      if (!kept(*d)) continue;
      if (d->kind == DK::Recipe) piece_recipe(*d);
      if (d->kind == DK::Space) piece_space(*d);
      if (d->kind == DK::Kind) piece_kind(*d);
      if (d->kind == DK::Always) piece_always(*d);
      if (d->kind == DK::Vector) piece_vector(*d);
      if (d->kind == DK::State) piece_state(*d);
      if (d->kind == DK::Screen) piece_screen(*d);
      if (d->kind == DK::Theme) piece_theme(*d);
      if (d->kind == DK::Target) cuts_note_ += "// The cut for " + d->name + " is left out: this build isn't for that target.\n";
    }
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Kind && kept(*d) && reached_.partial.count(d.get()) == 0) piece_apply(*d, d->name + "s");
    }
    fill_world();
    if (reached_.tools) note_stubs();
    LoweredCpp out;
    out.header = header(source);
    if (!checks_.empty()) out.check = check_file(source);
    out.world = world_;
    out.numbers = numbers_;
    out.skipped = skipped_;
    out.problems = problems_;
    out.uses = std::vector<Module*>(uses_.begin(), uses_.end());
    for (const auto& c : consts_) out.consts.insert(c.first);
    out.tunes = !tune_values_.empty();
    out.traced_nodes = traced_nodes_, out.traced_edges = traced_edges_;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Recipe && kept(*d) && has_parts(*d)) out.manifests.emplace_back(d->name + ".parts.json", recipe_manifest(project_, module_, *d, out.problems));
    }
    return out;
  }

 private:
  bool kept(const Decl& d) const {
    if (d.kind == DK::Always || d.kind == DK::Vector) return !reached_.entries && &module_ == reached_.entry;
    return reached_.keep.count(&d) != 0;
  }

  bool kept_part(Decl& recipe, const Decl& part) const {
    auto it = reached_.parts.find(&recipe);
    return it == reached_.parts.end() || it->second.count(&part) != 0;
  }

  static bool has_parts(const Decl& d) {
    for (const DeclP& m : d.members) {
      if (m->kind == DK::Part) return true;
    }
    return false;
  }

  void skip(const Span& span, const std::string& piece, const std::string& reason) { skipped_.push_back({span, piece, reason}); }

  std::string pad(int depth) const { return std::string(static_cast<size_t>(depth) * 2, ' '); }

  // --- Types ---

  std::string decl_type_name(const Decl& d) {
    auto it = home_.find(&d);
    if (it == home_.end()) throw Unsupported{"type `" + d.name + "` isn't top level"};
    Module* home = it->second;
    return home == &module_ && !qualify_ ? d.name : namespace_of(home->name) + "::" + d.name;
  }

  bool is_stubs(const Module* m) const { return m->name == "stubs"; }

  // A piece from another real module means including its header.
  void uses(Module* home) {
    if (home != &module_ && !is_stubs(home)) uses_.insert(home);
  }

  void need_type(Decl& d) {
    uses(home_[&d]);
    if (home_[&d] != &module_ && !is_stubs(home_[&d])) return;
    if (std::find(needed_types_.begin(), needed_types_.end(), &d) != needed_types_.end()) return;
    for (DeclP& f : d.members) {
      if (f->vtype != nullptr) cpp_type(f->vtype);
    }
    for (Param& p : d.params) {
      if (p.resolved != nullptr) cpp_type(p.resolved);
    }
    needed_types_.push_back(&d);
  }

  bool saw_known_ = false;  // A tool build: this rule has a `known`, so its loop says which row it's on.

  std::string cpp_type(const Type* t) {
    switch (t->kind) {
      case TK::Bool: return "bool";
      case TK::Text: return "std::string";
      case TK::List: return "std::vector<" + cpp_type(t->elem) + ">";
      case TK::Int: return (t->is_signed ? "int" : "uint") + std::to_string(t->bits) + "_t";
      case TK::Float: return t->rank == 1 ? "float" : "double";
      case TK::Vec3: return "mol::Vec3";
      case TK::Struct:
      case TK::Enum:
        if (t->decl->kind != DK::TypeStruct && t->decl->kind != DK::TypeEnum && t->decl->kind != DK::Event) throw Unsupported{"`" + t->name + "` has no C++ type yet"};
        need_type(*t->decl);
        return decl_type_name(*t->decl);
      case TK::Optional: return "std::optional<" + cpp_type(t->elem) + ">";
      case TK::Array: return "std::array<" + cpp_type(t->elem) + ", " + std::to_string(t->size) + ">";
      case TK::Row: return "mol::Row<" + face_type(*t->decl) + ">";
      default:
        throw Unsupported{"`" + t->name + "` has no C++ type yet"};
    }
  }

  // A row names its face, which stubs have to see before its module opens.
  std::string face_type(Decl& face) {
    if (std::find(row_faces_.begin(), row_faces_.end(), &face) == row_faces_.end()) row_faces_.push_back(&face);
    return namespace_of(home_[&face]->name) + "::" + face.name + "Face";
  }

  std::string param_decl(const Type* t, const std::string& name, bool is_mut = false) {
    std::string type = cpp_type(t);
    if (is_mut) return type + "& " + name;
    if (t->kind == TK::List || t->kind == TK::Text) return "const " + type + "& " + name;
    if (t->kind == TK::Struct || t->kind == TK::Optional || t->kind == TK::Array || t->kind == TK::Row) return "const " + type + "& " + name;
    return type + " " + name;
  }

  // --- Expressions ---

  std::string literal(const Expr& e) {
    std::string plain = literal_plain(e);
    if (!reached_.probe) return plain;
    std::string file = base_name(project_.files[size_t(e.span.file)].path);
    std::string key = file + ":" + std::to_string(e.span.line) + ":" + std::to_string(e.span.col);
    std::string in = probe_piece_.empty() ? "const" : probe_piece_;
    numbers_.push_back({key, e.text, in, e.type->name, source_text(e.span), std::strtod(e.text.c_str(), nullptr)});
    if (e.text.rfind("0x", 0) == 0) numbers_.back().value = std::strtod(e.text.c_str(), nullptr);
    return "molp::num<" + cpp_type(e.type) + ">(\"" + key + "\", " + plain + ")";
  }

  std::string source_text(const Span& span) {
    const std::string& text = project_.files[size_t(span.file)].text;
    size_t from = 0;
    for (int line = 1; line < span.line; line += 1) {
      size_t next = text.find('\n', from);
      if (next == std::string::npos) return "";
      from = next + 1;
    }
    size_t to = text.find('\n', from);
    std::string out = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
    size_t start = out.find_first_not_of(' ');
    return start == std::string::npos ? "" : out.substr(start);
  }

  std::string literal_plain(const Expr& e) {
    const Type* t = e.type;
    if (t == nullptr) throw Unsupported{"an untyped literal"};
    if (t->kind == TK::Float) {
      std::string text = e.text;
      if (e.kind == EK::Int && text.rfind("0x", 0) == 0) text = hex_digits(text);
      if (text.find('.') == std::string::npos && text.find('e') == std::string::npos && text.find('E') == std::string::npos) text += ".0";
      return t->rank == 1 ? text + "f" : text;
    }
    if (t->kind != TK::Int) throw Unsupported{"a literal of type " + t->name};
    if (t->frac > 0) return (t->ranged ? "int64_t(" : "int16_t(") + std::to_string(fixed_raw(std::strtod(e.text.c_str(), nullptr), t->frac)) + ")";
    // The magnitude of a lowest value has no signed spelling in C++: 2147483648 is a long, and 2^63 is out of range.
    unsigned long long magnitude = std::strtoull(e.text.c_str(), nullptr, 0);
    if (t->bits == 32 && t->is_signed && magnitude > 2147483647ull) return "int32_t(" + e.text + "u)";
    if (t->bits == 32) return t->is_signed ? e.text : e.text + "u";
    return cpp_type(t) + "(" + e.text + ")";
  }

  // `e` as a value of `want`, adding a conversion where its own type differs.
  // A write to `wraps` or `saturates`: what the range can't be sure of goes through it here.
  static std::string limit(Exact v) { return v == -(Exact(1) << 63) ? "(-9223372036854775807LL - 1)" : exact_text(v) + "LL"; }

  std::string as(const Expr& e, const Type* want, int parent) {
    if (want != nullptr && want->ranged && !want->write.empty() && written_past(e, want)) {
      std::string v = "int64_t(" + expr(e, 0) + ")", low = limit(want->lo), high = limit(want->hi);
      if (want->write == "wraps") return "mol::wrap_range(" + v + ", " + low + ", " + high + ")";
      return "mol::min<int64_t>(mol::max<int64_t>(" + v + ", " + low + "), " + high + ")";
    }
    if (e.type == want || want == nullptr || !is_numeric(want) || !is_numeric(e.type)) return expr(e, parent);
    if (cpp_type(want) == cpp_type(e.type)) return expr(e, parent);  // num and f64 are one C++ type.
    return cpp_type(want) + "(" + expr(e, 0) + ")";
  }

  std::string test(const Expr& e, int parent) {
    if (e.type != nullptr && e.type->kind == TK::Optional) return expr(e, kPrimary) + ".has_value()";
    return expr(e, parent);
  }

  // --- The Flow trace (E5): a play build's hooks, by the graph's node and edge numbers (flow_graph.hpp). Each is one test of
  // mol_trace::on, and none writes anything the game reads, so a play build plays the same with the trace on or off. ---

  int trace_node_of(const Decl& d) const { return reached_.flow != nullptr ? reached_.flow->node(&d) : -1; }

  // The edge from the node being lowered, if the graph has it.
  int trace_edge(const std::string& type, const Decl* to, const std::string& label) {
    if (reached_.flow == nullptr || trace_node_ < 0 || to == nullptr) return -1;
    auto it = reached_.flow->id_of.find(to);
    if (it == reached_.flow->id_of.end()) return -1;
    const int e = reached_.flow->edge(flow_edge_id(reached_.flow->nodes[size_t(trace_node_)].id, type, it->second, label));
    if (e >= 0) traced_edges_.insert(e);
    return e;
  }

  // Its sends of this event: an edge to each `on` it reaches.
  std::vector<int> trace_edges(const std::string& type, const std::string& event) {
    std::vector<int> out;
    if (reached_.flow == nullptr || trace_node_ < 0) return out;
    const std::string& from = reached_.flow->nodes[size_t(trace_node_)].id;
    for (size_t i = 0; i < reached_.flow->edges.size(); i += 1) {
      const FlowEdge& e = reached_.flow->edges[i];
      if (e.from == from && e.type == type && e.event == event) out.push_back(int(i)), traced_edges_.insert(int(i));
    }
    return out;
  }

  // A read of a field, reported where it's read: the value goes with the row that read it.
  std::string traced_read(const Decl& field, const std::string& text) {
    if (lvalue_) return text;
    const int e = trace_edge("reads", field.owner, field.name);
    return e < 0 ? text : "mol_trace::rd(" + std::to_string(e) + ", " + text + ")";
  }

  // The row being run, as the Scene's `objects` names it (views.cpp): KIND#KEY, KIND@ROW for a kind with no key, or a
  // state's own name. A lambda, so it's only spelled when the trace has room for it.
  std::string trace_object() {
    if (cur_kind_->kind == DK::State) return "[&] { return mol_trace::state(" + cpp_string(cur_kind_->name) + "); }";
    for (DeclP& m : cur_kind_->members) {
      if (m->kind == DK::Key) return "[&] { return mol_trace::keyed(" + cpp_string(cur_kind_->name) + ", " + column(cpp_name(m->name, false), m->vtype) + ", r); }";
    }
    return "[&] { return mol_trace::at(" + cpp_string(cur_kind_->name) + ", r); }";
  }

  // `x = v` in a traced node: the value before and after, on its writes edge, and a transition it takes.
  void traced_assign(const Stmt& s, int depth, std::string& out) {
    lvalue_ = true;
    const std::string lhs = expr(*s.a, 0);
    lvalue_ = false;
    const std::string rhs = as(*s.b, s.a->type, 0);
    const Decl* var = s.a->decl;
    const int e = var != nullptr && var->kind == DK::Var ? trace_edge("writes", var->owner, var->name) : -1;
    if (e < 0) {
      out += pad(depth) + lhs + " = " + rhs + ";\n";
      return;
    }
    out += pad(depth) + "if (mol_trace::on) mol_trace::before(" + lhs + ");\n";
    out += pad(depth) + lhs + " = " + rhs + ";\n";
    out += pad(depth) + "if (mol_trace::on) mol_trace::wrote(" + std::to_string(e) + ", " + lhs + ");\n";
    if (s.b->kind != EK::Name) return;
    const std::string& from = reached_.flow->nodes[size_t(trace_node_)].id;
    for (size_t i = 0; i < reached_.flow->edges.size(); i += 1) {
      const FlowEdge& t = reached_.flow->edges[i];
      if (t.type != "transition" || t.from != from || t.field != var->name || t.value != s.b->text) continue;
      // The `when VAR == VALUE` it goes to reads this same var.
      const int to = reached_.flow->node_at.count(t.to) ? reached_.flow->node_at.at(t.to) : -1;
      if (to < 0) continue;
      const Decl& target = *reached_.flow->nodes[size_t(to)].decl;
      const Expr* cond = target.cond ? target.cond.get() : target.moved_cond;
      if (cond == nullptr || cond->kids.size() != 2 || (cond->kids[0]->decl != var && cond->kids[1]->decl != var)) continue;
      traced_edges_.insert(int(i));
      out += pad(depth) + "if (mol_trace::on) mol_trace::moved(" + std::to_string(i) + ", " + lhs + ");\n";
    }
  }

  std::string name_expr(const Expr& e) {
    switch (e.ref) {
      case Ref::Local:
      case Ref::Param:
        if (in_part_ && e.text == "identity") return "identity_";
        if (in_recipe_ && e.text == "identity") return "identity()";
        return cpp_name(e.text, in_rule_);
      case Ref::Const:
        return const_name(e);
      case Ref::Stub:
        return stub_const(*e.decl);
      case Ref::Enum:
        cpp_type(e.type);
        return decl_type_name(*e.type->decl) + "::" + e.text;
      case Ref::Member:
        if (e.decl == nullptr && !row_face_.empty()) return row_face_ + "." + cpp_name(e.text, false) + "[i]";
        return member_read(e);
      case Ref::Builtin:
        if (e.text == "any") return "sample.any<" + cpp_type(e.type) + ">()";
        if (e.text == "unit") return "sample.direction()";
        if (e.text == "TICK" && e.type->frac > 0) return "int16_t(" + std::to_string(fixed_raw(120, e.type->frac)) + ")";
        if (e.text == "TICK") return is_int(e.type) ? cpp_type(e.type) + "(mol::TICK)" : "mol::TICK";
        if (e.text == "inf") return "mol::inf";
        if (e.text == "nan") return "std::numeric_limits<double>::quiet_NaN()";
        if (e.text == "zeros") return "{}";
        if (e.text == "tick") {
          uses_tick_ = true;
          return e.type->kind == TK::Int && e.type->bits == 64 && e.type->is_signed ? "tick" : cpp_type(e.type) + "(tick)";
        }
        if (e.text == "now") {
          uses_live_ = true;
          return "mol_live::now()";
        }
        throw Unsupported{"`" + e.text + "` has no C++ yet"};
      default:
        throw Unsupported{"`" + e.text + "` has no C++ yet"};
    }
  }

  std::string const_name(const Expr& e) {
    if (e.decl == nullptr) throw Unsupported{"reads a const with no declaration"};
    Module* home = home_[e.decl];
    if (home == &module_) return cpp_name(e.decl->name, false);
    uses(home);
    return namespace_of(home->name) + "::" + cpp_name(e.decl->name, false);
  }

  std::string column(const std::string& name, const Type* type) {
    if (!in_rule_) throw Unsupported{"a row field outside a rule"};
    std::string cpp = cpp_type(type);
    read_columns_.insert(name);
    if (std::find_if(rule_columns_.begin(), rule_columns_.end(), [&](const auto& c) { return c.first == name; }) == rule_columns_.end()) {
      rule_columns_.emplace_back(name, cpp);
    }
    return "t." + name + "[r]";
  }

  // `game.ledger` read from outside the state: it's a one-row table, handed to the rule as a read-only argument, so a read sees what the state holds now.
  std::string state_read(Decl& state, const Expr& e) {
    Decl* m = nullptr;
    for (DeclP& d : state.members) {
      if (d->name == e.text && (d->kind == DK::Var || d->kind == DK::Let)) m = d.get();
    }
    if (m == nullptr) throw Unsupported{"`" + format_expr(e) + "` isn't a value of that state"};
    if (cur_kind_ == &state) {
      if (m->kind == DK::Let) return m->vtype != nullptr && m->vtype->kind == TK::Query ? let_read(*m) : traced_read(*m, let_read(*m));
      return traced_read(*m, column(cpp_name(e.text, false), m->vtype));
    }
    if (m->kind != DK::Var) throw Unsupported{"a state's let is read inside its own module's state and screens, so far"};
    if (std::find(rule_states_.begin(), rule_states_.end(), &state) == rule_states_.end()) rule_states_.push_back(&state);
    auto& columns = tables_[state.name + "s"];
    std::pair<std::string, std::string> column_entry{cpp_name(e.text, false), cpp_type(m->vtype)};
    if (std::find(columns.begin(), columns.end(), column_entry) == columns.end()) columns.push_back(column_entry);
    return traced_read(*m, "state_" + state.name + "." + cpp_name(e.text, false) + "[0]");
  }

  std::string member_read(const Expr& e) {
    Decl* m = e.decl;
    if (m == nullptr) throw Unsupported{"a query column"};
    switch (m->kind) {
      case DK::Var:
      case DK::In:
      case DK::Key:
        return traced_read(*m, column(cpp_name(e.text, false), m->vtype));
      case DK::Let:
        return m->vtype != nullptr && m->vtype->kind == TK::Query ? let_read(*m) : traced_read(*m, let_read(*m));
      case DK::Art:
        return column(cpp_name(e.text, false), identity_of(*m));
      default:
        throw Unsupported{"reads `" + e.text + "` whole"};
    }
  }

  // What a whole art reads as: its recipe's identity, in that row.
  const Type* identity_of(Decl& art) {
    if (art.value->type == nullptr || art.value->type->kind != TK::Recipe) throw Unsupported{"art `" + art.name + "` isn't from a recipe"};
    for (DeclP& p : art.value->type->decl->members) {
      if (p->kind == DK::Identity) return p->vtype;
    }
    throw Unsupported{"art `" + art.name + "` has no identity"};
  }

  // A let becomes a local at the top of the loop. It's the value at the start of this row's rule,
  // so a read after this rule has written something it reads would be stale, and that's refused.
  std::string let_read(Decl& m) {
    std::string name = cpp_name(m.name, true);
    auto it = hoisted_.find(&m);
    if (it == hoisted_.end()) {
      std::set<std::string> outer = std::move(read_columns_);
      read_columns_.clear();
      int saved = indent_;
      indent_ = 2;
      bool query = m.vtype->kind == TK::Query;
      std::string value = query ? query_rows(*m.value) : as(*m.value, m.vtype, 0);
      indent_ = saved;
      std::string type = query ? "mol::Rows" : cpp_type(m.vtype);
      prelude_ += pad(2) + "const " + type + " " + name + " = " + value + ";\n";
      it = hoisted_.emplace(&m, read_columns_).first;
      read_columns_ = std::move(outer);
    }
    for (const std::string& column : it->second) {
      read_columns_.insert(column);
      if (written_.count(column) != 0) throw Unsupported{"reads let `" + m.name + "` after writing `" + column + "`, which it reads"};
    }
    return name;
  }

  // A query is the row numbers it holds. `near` and `where` run over last tick's face.
  std::string query_rows(const Expr& e) {
    if (e.kind == EK::Name && e.ref == Ref::Member && e.decl != nullptr && e.decl->kind == DK::Let) return let_read(*e.decl);
    if (e.kind == EK::Name && e.ref == Ref::Face && e.decl != nullptr) return "mol::every(" + face_param(*e.decl) + ".count)";
    if (e.kind != EK::Call || e.ref != Ref::Method) throw Unsupported{"`" + format_expr(e) + "` isn't a query lowered yet"};
    const Expr& callee = *e.kids[0];
    const Expr& base = *callee.kids[0];
    if (callee.text == "near") {
      if (base.kind != EK::Name || base.ref != Ref::Face || base.decl == nullptr) throw Unsupported{"near runs on a face"};
      std::string face = face_param(*base.decl);
      std::string place = face_place(*base.decl);
      return "mol::near(" + face + ".count, [&](size_t i) { return " + face + "." + place + "; }, " + as(*e.kids[1], project_.types->vec3(), 0) + ", " + as(*e.kids[2], project_.types->num(), 0) + ")";
    }
    if (callee.text == "where") {
      if (query_face_.count(&base) == 0) query_face_[&base] = query_base(base);
      std::string saved = row_face_;
      row_face_ = query_face_[&base];
      std::string test = expr(*e.kids[1], 0);
      row_face_ = saved;
      return "mol::where(" + query_rows(base) + ", [&](size_t i) { return " + test + "; })";
    }
    throw Unsupported{"query `" + callee.text + "` isn't lowered yet"};
  }

  // The face a query reads, found by walking back to Ships.near(...).
  std::string query_base(const Expr& e) {
    const Expr* at = &e;
    while (at->kind == EK::Call) at = at->kids[0]->kids[0].get();
    if (at->kind == EK::Name && at->ref == Ref::Face) return face_param(*at->decl);
    if (at->kind == EK::Name && at->ref == Ref::Member && at->decl != nullptr && at->decl->kind == DK::Let) return query_base(*at->decl->value);
    throw Unsupported{"can't tell which face this query reads"};
  }

  std::string face_param(Decl& face) {
    const bool foreign = home_[&face] != &module_;
    if (foreign && (cur_kind_ == nullptr || !cur_kind_->behaviour)) throw Unsupported{"reads face `" + face.name + "` from another module"};
    std::string name;
    for (char c : face.name) name += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    if (foreign) {
      uses(home_[&face]);
      // Keep the existing local spelling; imported aliases encode the exact module and face identities.
      auto hex = [](const std::string& text) {
        std::string out;
        for (unsigned char c : text) { out += "0123456789abcdef"[c >> 4]; out += "0123456789abcdef"[c & 15]; }
        return out;
      };
      name = "face_" + hex(home_[&face]->name) + "_" + hex(face.name);
      bool collision = true;
      while (collision) {
        collision = false;
        for (const auto& d : module_.decls) if (d->kind == DK::Face) {
          std::string local;
          for (char c : d->name) local += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
          if (local == name) { name += "_"; collision = true; break; }
        }
      }
    }
    if (std::find(rule_faces_.begin(), rule_faces_.end(), &face) == rule_faces_.end()) rule_faces_.push_back(&face);
    return name;
  }

  // Where a row of a face is: its `at` field, or the `at` of its first field that has one.
  std::string face_place(Decl& face) {
    for (DeclP& f : face.members) {
      if (f->name == "at" && f->vtype->kind == TK::Vec3) return "at[i]";
    }
    for (DeclP& f : face.members) {
      if (f->vtype->kind != TK::Struct) continue;
      for (DeclP& inner : f->vtype->decl->members) {
        if (inner->name == "at" && inner->vtype != nullptr && inner->vtype->kind == TK::Vec3) return f->name + "[i].at";
      }
    }
    throw Unsupported{"face `" + face.name + "` has no `at` to say where a row is"};
  }

  // design.shield.capacity is fixed at spawn, so it's a flat column: design_shield_capacity.
  bool art_path(const Expr& e, std::string& out) {
    if (e.kind == EK::Name) {
      if (e.ref == Ref::Member && e.decl != nullptr && e.decl->kind == DK::Art) {
        out = e.text;
        return true;
      }
      return false;
    }
    if (e.kind != EK::Field || !art_path(*e.kids[0], out)) return false;
    out += "_" + e.text;
    std::string base = art_dots(*e.kids[0]);
    bool length = e.text == "count" && e.kids[0]->type != nullptr && e.kids[0]->type->kind == TK::List;
    art_fields_[out] = length ? base + ".size()" : base + "." + cpp_name(e.text, false);
    return true;
  }

  std::string art_dots(const Expr& e) {
    if (e.kind == EK::Name) return "";
    std::string base = art_dots(*e.kids[0]);
    return base + "." + cpp_name(e.text, false);
  }

  std::string call_args(const Expr& e) {
    const std::vector<Param>& params = e.decl->params;
    std::vector<std::string> args(params.size());
    size_t skip = e.receiver ? 1 : 0;
    if (e.receiver) args[0] = expr(*e.kids[0]->kids[0], 0);
    for (size_t i = 1; i < e.kids.size(); i += 1) {
      size_t slot = i - 1 + skip;
      const std::string& named = e.arg_names[i - 1];
      if (!named.empty()) {
        for (size_t k = 0; k < params.size(); k += 1) {
          if (params[k].name == named) slot = k;
        }
      }
      if (e.arg_mut[i - 1]) {
        args[slot] = expr(*e.kids[i], 0);
        std::string path = root_column(*e.kids[i]);
        if (!path.empty()) pending_writes_.insert(path);
        continue;
      }
      args[slot] = as(*e.kids[i], params[slot].resolved, 0);
    }
    std::string out;
    for (size_t i = 0; i < args.size(); i += 1) out += (i > 0 ? ", " : "") + args[i];
    return out;
  }

  // A conversion of `src`, a value of the type its argument has (a double, if that's real). `e.word` says what it does.
  std::string cast_text(const Expr& e, const std::string& src) {
    const Type* from = e.kids[1]->type;
    const Type* to = e.type;
    std::string type = cpp_type(to);
    const std::string& word = e.word;
    if (word == "bits") return "std::bit_cast<" + type + ">(" + cpp_type(from) + "(" + src + "))";
    int by = to->frac - from->frac;
    std::string raw = from->ranged ? "int64_t(" : "int32_t(";  // What the steps are counted in on the way.
    if (word == "clamp") {
      if (is_float(from)) return to->frac > 0 ? "mol::clamp_fixed(" + src + ", " + std::to_string(to->frac) + ")" : "mol::clamp_real<" + type + ">(" + src + ")";
      if (to->frac > 0 && from->frac == 0) return "mol::clamp_to_fixed(" + src + ", " + std::to_string(to->frac) + ")";
      if (by > 0) return "mol::clamp_int<" + type + ">(" + raw + src + ") * " + std::to_string(1 << by) + ")";
      if (by < 0) return "mol::clamp_int<" + type + ">(" + raw + src + ") >> " + std::to_string(-by) + ")";
      return "mol::clamp_int<" + type + ">(" + src + ")";
    }
    if (is_float(from) && to->frac > 0) return "mol::to_fixed(" + src + ", " + std::to_string(to->frac) + ")";
    if (is_float(from) && is_int(to)) {
      if (word == "floor") return "mol::to_int<" + type + ">(mol::floor(double(" + src + ")))";
      if (word == "ceil") return "mol::to_int<" + type + ">(mol::ceil(double(" + src + ")))";
      if (word == "round") return "mol::to_int<" + type + ">(mol::round(double(" + src + ")))";
      return "mol::to_int<" + type + ">(" + src + ")";
    }
    if (from->frac > 0 && is_float(to)) return "mol::from_fixed<" + type + ">(" + src + ", " + std::to_string(from->frac) + ")";
    if (by != 0 && is_int(to) && is_int(from)) {
      // Between scales: up wraps, down floors unless the word says otherwise. Both are arithmetic shifts on the raw value.
      if (by > 0) return type + "(mol::mul(" + raw + src + "), " + raw + std::to_string(1 << by) + ")))";
      if (word == "ceil" || word == "trunc" || word == "round" || word == "near") return type + "(mol::step_down(" + raw + src + "), " + std::to_string(-by) + ", mol::Step::" + word + "))";
      return type + "(" + raw + src + ") >> " + std::to_string(-by) + ")";
    }
    return type + "(" + src + ")";
  }

  std::string call_expr(const Expr& e) {
    switch (e.ref) {
      case Ref::Cast: {
        const Expr& x = *e.kids[1];
        std::string src = is_float(x.type) ? as(x, project_.types->f64(), 0) : expr(x, 0);
        if (e.word != "known" || !reached_.tools) return cast_text(e, src);
        // In a run, a miss is reported. Shipped, it's the same conversion with no check.
        saw_known_ = true;
        return "[&](auto x_) { return mol::known_check(" + cast_text(e, "x_") + ", x_, " + std::to_string(x.type->frac) + ", " + std::to_string(e.type->frac) + ", \"" + project_.files[size_t(e.span.file)].path.substr(project_.files[size_t(e.span.file)].path.rfind('/') + 1) + ":" + std::to_string(e.span.line) + ": " + format_expr(e) + "\"); }(" + src + ")";
      }
      case Ref::Fn: {
        Module* home = home_[e.decl];
        uses(home);
        std::string name = cpp_name(e.decl->name, false);
        return (home == &module_ ? name : namespace_of(home->name) + "::" + name) + "(" + call_args(e) + ")";
      }
      case Ref::Build: {
        if (e.decl == nullptr) {
          std::string out = "mol::Vec3{";
          for (size_t i = 1; i < e.kids.size(); i += 1) out += (i > 1 ? ", " : "") + as(*e.kids[i], project_.types->f64(), 0);
          return out + "}";
        }
        return cpp_type(e.type) + "{" + call_args(e) + "}";
      }
      case Ref::Stub: {
        for (const Param& p : e.decl->params) {
          if (p.resolved != nullptr && p.resolved->kind != TK::Any) cpp_type(p.resolved);
        }
        need_stub(*e.decl);
        return decl_stub_name(*e.decl) + "(" + call_args(e) + ")";
      }
      case Ref::Builtin:
        return builtin(e);
      case Ref::Space:
        return decl_type_name_any(*e.decl) + "_space{" + call_args(e) + "}";
      case Ref::Method:
        return row_query(e);
      default:
        throw Unsupported{"`" + format_expr(*e.kids[0]) + "` has no C++ yet"};
    }
  }

  // Queries that give one row: `Ships.get(id)` and `rows.first(s => ...)`.
  std::string row_query(const Expr& e) {
    const Expr& callee = *e.kids[0];
    const Expr& base = *callee.kids[0];
    if (callee.text == "get") {
      if (base.kind != EK::Name || base.ref != Ref::Face || base.decl == nullptr) throw Unsupported{"get runs on a face"};
      // get_row takes an optional key. A plain key, or none, is made one of the face's key type.
      const Expr& key = *e.kids[1];
      std::string value = expr(key, 0);
      Decl* held = face_key(*base.decl);
      if (held == nullptr) throw Unsupported{"get on a face with no key"};
      if (key.kind == EK::None || key.type == nullptr || key.type->kind != TK::Optional) value = "std::optional<" + cpp_type(held->vtype) + ">(" + value + ")";
      return "mol::get_row(" + face_param(*base.decl) + ", " + value + ")";
    }
    if (callee.text == "first") {
      const Expr& arrow = *e.kids[1];
      const Type* row = e.type->elem;
      return "mol::first_row(" + query_base(base) + ", " + query_rows(base) + ", [&](const " + cpp_type(row) + "& " + cpp_name(arrow.bind, in_rule_) + ") { return " + test(*arrow.kids[0], 0) + "; })";
    }
    if (callee.text == "closest") {
      const Expr& arrow = *e.kids[1];
      const Type* row = e.type->elem;
      return "mol::closest_row(" + query_base(base) + ", " + query_rows(base) + ", [&](const " + cpp_type(row) + "& " + cpp_name(arrow.bind, in_rule_) + ") { return double(" + expr(*arrow.kids[0], 0) + "); })";
    }
    throw Unsupported{"`" + callee.text + "` isn't a row query"};
  }

  // `ships.design` is stubs::ships::design. `Home.dock`, a stub on a type, is stubs::Home_dock.
  std::string stub_space(const Decl& d) {
    size_t dot = d.name.find('.');
    std::string space = namespace_of(home_[&d]->name);
    if (dot == std::string::npos || has_upper_start(d.name)) return space;
    return space + "::" + d.name.substr(0, dot);
  }

  std::string stub_short(const Decl& d) {
    size_t dot = d.name.find('.');
    if (dot == std::string::npos) return cpp_name(d.name, false);
    if (has_upper_start(d.name)) return d.name.substr(0, dot) + "_" + d.name.substr(dot + 1);
    return cpp_name(d.name.substr(dot + 1), false);
  }

  std::string decl_stub_name(const Decl& d) { return stub_space(d) + "::" + stub_short(d); }

  void need_stub(Decl& d) {
    d.vtype = d.vtype != nullptr ? d.vtype : project_.types->void_type();
    cpp_type(d.vtype);
    if (std::find(needed_stubs_.begin(), needed_stubs_.end(), &d) == needed_stubs_.end()) needed_stubs_.push_back(&d);
  }

  // `stub const input.fire: bool` is what a player holds, so a run sets it. Any other stub is the host's to provide.
  void note_stubs() {
    for (Decl* d : needed_stubs_) {
      if (d->kind == DK::Const && d->name.rfind("input.", 0) == 0) {
        qualify_ = true;
        world_.inputs.push_back({d->name, stub_space(*d), stub_short(*d), cpp_type(d->vtype)});
        qualify_ = false;
      } else {
        world_.stubs.push_back(d->name);
      }
    }
  }

  std::string stub_const(Decl& d) {
    need_stub(d);
    return decl_stub_name(d);
  }

  std::string builtin(const Expr& e) {
    const std::string& name = e.text;
    const Type* t = e.type;
    if (name == "entropy") {
      uses_live_ = true;
      return "mol_live::entropy()";
    }
    if (name == "round") {
      std::string inner = "mol::round(" + as(*e.kids[1], project_.types->f64(), 0) + ")";
      return is_int(t) ? "mol::to_int<" + cpp_type(t) + ">(" + inner + ")" : cpp_type(t) + "(" + inner + ")";
    }
    if (name == "min" || name == "max" || name == "wrap" || name == "mix" || name == "div" || name == "rem") {
      std::string out = "mol::" + name + "(";
      for (size_t i = 1; i < e.kids.size(); i += 1) out += (i > 1 ? ", " : "") + as(*e.kids[i], t, 0);
      return out + ")";
    }
    // Top end last, so a low above the high gives the high, as it does everywhere.
    if (name == "clamp") return "mol::min(mol::max(" + as(*e.kids[1], t, 0) + ", " + as(*e.kids[2], t, 0) + "), " + as(*e.kids[3], t, 0) + ")";
    if (name == "code_at" || name == "utf16_at") return "mol::" + name + "(" + expr(*e.kids[1], 0) + ", " + expr(*e.kids[2], 0) + ")";
    if (name == "datan2" || name == "dpow" || name == "dhypot" || name == "rotl") {
      std::string out = "mol::" + name + "(";
      for (size_t i = 1; i < e.kids.size(); i += 1) out += (i > 1 ? ", " : "") + expr(*e.kids[i], 0);
      return out + ")";
    }
    return "mol::" + name + "(" + expr(*e.kids[1], 0) + ")";
  }

  // "a {b} c": runs of text and holes, joined. Each hole prints through mol::shown.
  std::string text_with_holes(const Expr& e) {
    std::string quoted = e.text.substr(1, e.text.size() - 2), out = "(std::string()", run;
    size_t part = 0;
    for (size_t i = 0; i < quoted.size(); i += 1) {
      if (quoted[i] != '{') {
        run += quoted[i];
        continue;
      }
      size_t close = quoted.find('}', i);
      if (part >= e.parts.size() || close == std::string::npos) throw Unsupported{"a hole in this text"};
      if (!run.empty()) out += " + " + cpp_string(run);
      run.clear();
      out += " + mol::shown(" + expr(*e.parts[part], 0) + ")";
      part += 1;
      i = close;
    }
    if (!run.empty()) out += " + " + cpp_string(run);
    return out + ")";
  }

  // list, join, least and most: a loop that builds, each pass in order, so a fold's result is one value.
  std::string build_fold(const Expr& e) {
    std::string acc = "total_" + std::to_string(fold_depth_) + "_";
    std::string type = cpp_type(e.type);
    std::string index_type = cpp_type(e.kids[0]->type);
    std::string var = cpp_name(e.bind, in_rule_);
    fold_depth_ += 1;
    int inner_indent = indent_ + 1;
    int saved = indent_;
    indent_ = inner_indent + 1;
    std::string body = e.text == "list" || e.text == "join" ? expr(*e.kids[2], 0) : as(*e.kids[2], e.type, 0);
    indent_ = saved;
    fold_depth_ -= 1;
    std::string start = e.text == "least" ? "mol::inf" : e.text == "most" ? "-mol::inf" : "";
    std::string step;
    if (e.text == "list") step = acc + ".push_back(" + body + ");";
    if (e.text == "join") step = "{ auto part_ = " + body + "; " + acc + ".insert(" + acc + ".end(), part_.begin(), part_.end()); }";
    if (e.text == "least") step = acc + " = mol::min(" + acc + ", " + body + ");";
    if (e.text == "most") step = acc + " = mol::max(" + acc + ", " + body + ");";
    std::string out = global_ ? "[] {\n" : "[&] {\n";
    out += pad(inner_indent) + type + " " + acc + (start.empty() ? "" : " = " + start) + ";\n";
    out += pad(inner_indent) + "for (" + index_type + " " + var + " = " + expr(*e.kids[0], 0) + "; " + var + " < " + expr(*e.kids[1], kCompare + 1) + "; " + var + " += 1) {\n";
    out += pad(inner_indent + 1) + step + "\n";
    out += pad(inner_indent) + "}\n";
    out += pad(inner_indent) + "return " + acc + ";\n";
    out += pad(indent_) + "}()";
    return out;
  }

  // fold: one value, changed turn by turn inside the expression, so nothing outside it ever sees it change.
  std::string carry_fold(const Expr& e) {
    std::string type = cpp_type(e.type);
    std::string index_type = cpp_type(e.kids[0]->type);
    std::string var = cpp_name(e.bind, in_rule_);
    std::string acc = cpp_name(e.acc, in_rule_);
    fold_depth_ += 1;
    int inner_indent = indent_ + 1;
    int saved = indent_;
    std::string start = as(*e.kids[3], e.type, 0);
    indent_ = inner_indent + 1;
    std::string body = as(*e.kids[2], e.type, 0);
    indent_ = saved;
    fold_depth_ -= 1;
    std::string out = global_ ? "[] {\n" : "[&] {\n";
    out += pad(inner_indent) + type + " " + acc + " = " + start + ";\n";
    out += pad(inner_indent) + "for (" + index_type + " " + var + " = " + expr(*e.kids[0], 0) + "; " + var + " < " + expr(*e.kids[1], kCompare + 1) + "; " + var + " += 1) {\n";
    out += pad(inner_indent + 1) + acc + " = " + body + ";\n";
    out += pad(inner_indent) + "}\n";
    out += pad(inner_indent) + "return " + acc + ";\n";
    out += pad(indent_) + "}()";
    return out;
  }

  std::string fold(const Expr& e, const std::string& seed) {
    if (e.text == "fold") return carry_fold(e);
    if (e.text != "sum" && e.text != "product") return build_fold(e);
    std::string acc = fold_depth_ == 0 ? "total_" : "total_" + std::to_string(fold_depth_) + "_";
    std::string type = cpp_type(e.type);
    std::string index_type = cpp_type(e.kids[0]->type);
    std::string start = seed;
    if (start.empty()) start = e.text == "sum" ? cpp_zero(e.type, "0") : e.type->frac > 0 ? "int16_t(" + std::to_string(1 << e.type->frac) + ")" : cpp_zero(e.type, "1");
    std::string var = cpp_name(e.bind, in_rule_);
    fold_depth_ += 1;
    int inner_indent = indent_ + 1;
    int saved = indent_;
    indent_ = inner_indent + 1;
    std::string body = as(*e.kids[2], e.type, 0);
    indent_ = saved;
    fold_depth_ -= 1;
    std::string step;
    // Unsigned too: uint16_t *= promotes to int and can overflow it.
    bool wrapping = e.type->kind == TK::Int && (e.type->is_signed || e.text == "product");
    if (e.text == "product" && e.type->frac > 0) {
      step = acc + " = mol::qmul(" + acc + ", " + body + ", " + std::to_string(e.type->frac) + ");";
    } else if (wrapping) {
      step = acc + " = mol::" + (e.text == "sum" ? "add" : "mul") + "(" + acc + ", " + body + ");";
    } else {
      step = acc + (e.text == "sum" ? " += " : " *= ") + body + ";";
    }
    std::string out = global_ ? "[] {\n" : "[&] {\n";
    out += pad(inner_indent) + type + " " + acc + " = " + start + ";\n";
    out += pad(inner_indent) + "for (" + index_type + " " + var + " = " + expr(*e.kids[0], 0) + "; " + var + " < " + expr(*e.kids[1], kCompare + 1) + "; " + var + " += 1) {\n";
    out += pad(inner_indent + 1) + step + "\n";
    out += pad(inner_indent) + "}\n";
    out += pad(inner_indent) + "return " + acc + ";\n";
    out += pad(indent_) + "}()";
    return out;
  }

  std::string cpp_zero(const Type* t, const std::string& digit) {
    if (t->kind == TK::Float) return t->rank == 1 ? digit + ".0f" : digit + ".0";
    return cpp_type(t) + "(" + digit + ")";
  }

  std::string binary(const Expr& e, int parent) {
    const std::string& op = e.text;
    const Expr& l = *e.kids[0];
    const Expr& r = *e.kids[1];
    const Type* t = e.type;
    if (op == "and") return wrap_if(kAnd < parent, test(l, kAnd) + " && " + test(r, kAnd + 1));
    if (op == "or") return wrap_if(kOr < parent, test(l, kOr) + " || " + test(r, kOr + 1));
    if (op == "==" || op == "!=") {
      if (r.kind == EK::None && r.ref != Ref::Enum) return wrap_if(op == "==" && kUnary < parent, (op == "==" ? "!" : "") + expr(l, kPrimary) + ".has_value()");
      const Type* shared = wider(l.type, r.type);
      return wrap_if(kEq < parent, as(l, shared, kEq) + " " + op + " " + as(r, shared, kEq + 1));
    }
    if (op == "<" || op == "<=" || op == ">" || op == ">=") {
      const Type* shared = wider(l.type, r.type);
      return wrap_if(kCompare < parent, as(l, shared, kCompare) + " " + op + " " + as(r, shared, kCompare + 1));
    }
    if (op == "^") return "mol::pow(" + as(l, t, 0) + ", " + as(r, project_.types->i32(), 0) + ")";
    if (op == "&" || op == "|" || op == "xor") {
      int prec = op == "&" ? kBitAnd : op == "|" ? kBitOr : kBitXor;
      std::string sym = op == "xor" ? "^" : op;
      std::string text = as(l, t, prec) + " " + sym + " " + as(r, t, prec + 1);
      if (t->bits < 32) return cpp_type(t) + "(" + text + ")";
      return wrap_if(prec < parent, text);
    }
    if (op == "<<" || op == ">>") {
      if (r.kind == EK::Int && t->bits >= 32) {
        bool safe_left = op == ">>" || !t->is_signed;
        if (safe_left) return wrap_if(kShift < parent, expr(l, kShift) + " " + op + " " + as(r, project_.types->i32(), kShift + 1));
      }
      return std::string(op == "<<" ? "mol::shl(" : "mol::shr(") + as(l, t, 0) + ", " + as(r, project_.types->i32(), 0) + ")";
    }
    if (t->kind == TK::Int && t->frac > 0 && (op == "*" || op == "/")) {
      if (t->ranged) return std::string(op == "*" ? "mol::rmul(" : "mol::rdiv(") + as(l, t, 0) + ", " + as(r, t, 0) + ", " + std::to_string(t->frac) + ")";
      return std::string(op == "*" ? "mol::qmul(" : "mol::qdiv(") + as(l, t, 0) + ", " + as(r, t, 0) + ", " + std::to_string(t->frac) + ")";
    }
    // + - * /
    if (t->kind == TK::Vec3) {
      int prec = op == "+" || op == "-" ? kAdd : kMul;
      return wrap_if(prec < parent, expr(l, prec) + " " + op + " " + expr(r, prec + 1));
    }
    // a * product(...) and a + sum(...) are chains: a * e0 * e1 ..., left to right.
    if (r.kind == EK::Fold && ((op == "*" && r.text == "product") || (op == "+" && r.text == "sum"))) {
      return fold(r, as(l, r.type, 0));
    }
    if (op == "/" && (is_int(l.type) || is_int(r.type))) {
      return wrap_if(kMul < parent, cpp_type(t) + "(" + expr(l, 0) + ") / " + cpp_type(t) + "(" + expr(r, 0) + ")");
    }
    if (t->kind == TK::Int && t->is_signed) {
      const char* fn = op == "+" ? "add" : op == "-" ? "sub" : "mul";
      return std::string("mol::") + fn + "(" + as(l, t, 0) + ", " + as(r, t, 0) + ")";
    }
    int prec = op == "+" || op == "-" ? kAdd : kMul;
    if (op == "*" && t->kind == TK::Int && t->bits == 16) return "mol::mul(" + as(l, t, 0) + ", " + as(r, t, 0) + ")";
    std::string text = as(l, t, prec) + " " + op + " " + as(r, t, prec + 1);
    if (t->kind == TK::Int && t->bits < 32) return cpp_type(t) + "(" + text + ")";
    return wrap_if(prec < parent, text);
  }

  const Type* wider(const Type* a, const Type* b) {
    if (!is_numeric(a) || !is_numeric(b)) return nullptr;
    return widens_to(a, b) ? b : a;
  }

  std::string expr(const Expr& e, int parent) {
    std::string text = expr_plain(e, parent);
    if (e.unwrap) return wrap_if(kUnary < parent, "*" + text);
    return text;
  }

  std::string expr_plain(const Expr& e, int parent) {
    switch (e.kind) {
      case EK::Int:
      case EK::Float:
        return literal(e);
      case EK::Str:
        if (!e.parts.empty()) return text_with_holes(e);
        return "std::string(" + e.text + ")";
      case EK::Bool:
        return e.text;
      case EK::None:
        if (e.ref == Ref::Enum) {
          cpp_type(e.type);
          return decl_type_name(*e.type->decl) + "::none";
        }
        return "std::nullopt";
      case EK::Name:
        return name_expr(e);
      case EK::Field: {
        if (e.ref == Ref::Stub) return stub_const(*e.decl);
        if (e.ref == Ref::Const) return const_name(e);
        if (e.kids[0]->kind == EK::Name && e.kids[0]->ref == Ref::State && e.kids[0]->decl != nullptr) return state_read(*e.kids[0]->decl, e);
        std::string path;
        if (art_path(e, path)) return column(path, e.type);
        if (e.kids[0]->kind == EK::Self) return member_read(e);
        if (e.kids[0]->type != nullptr && e.kids[0]->type->kind == TK::Row) {
          std::string row = expr(*e.kids[0], kPrimary);
          face_type(*e.kids[0]->type->decl);
          return row + ".face->" + cpp_name(e.text, false) + "[" + row + ".i]";
        }
        if (e.kids[0]->type != nullptr && e.kids[0]->type->kind == TK::Query && e.text == "count") return "int32_t(" + query_rows(*e.kids[0]) + ".size())";
        if (e.kids[0]->type != nullptr && (e.kids[0]->type->kind == TK::List || e.kids[0]->type->kind == TK::Array) && e.text == "count") return "int32_t(" + expr(*e.kids[0], kPrimary) + ".size())";
        return expr(*e.kids[0], kPrimary) + "." + cpp_name(e.text, false);
      }
      case EK::InRange: {
        const Type* shared = wider(e.kids[0]->type, wider(e.kids[1]->type, e.kids[2]->type));
        return "mol::in_range<" + cpp_type(shared) + ">(" + as(*e.kids[0], shared, 0) + ", " + as(*e.kids[1], shared, 0) + ", " + as(*e.kids[2], shared, 0) + ")";
      }
      case EK::Index:
        return expr(*e.kids[0], kPrimary) + "[" + expr(*e.kids[1], 0) + "]";
      case EK::Call:
        return call_expr(e);
      case EK::Unary:
        if (e.text == "!") return wrap_if(kUnary < parent, "!" + test(*e.kids[0], kUnary));
        if (e.type->kind == TK::Int) return "mol::neg(" + as(*e.kids[0], e.type, 0) + ")";
        return wrap_if(kUnary < parent, "-" + expr(*e.kids[0], kPrimary));
      case EK::Binary:
        return binary(e, parent);
      case EK::If: {
        // One arm `none` and the other a value: C++ needs both to name the optional.
        bool optional = e.kids[1]->kind == EK::None || e.kids[2]->kind == EK::None;
        const Expr& valued = *e.kids[e.kids[1]->kind == EK::None ? 2 : 1];
        const std::string wrapped = optional ? "std::optional<" + cpp_type(valued.type) + ">" : "";
        const auto arm = [&](const Expr& a, int level) { return a.kind == EK::None ? std::string("std::nullopt") : optional ? wrapped + "(" + as(a, valued.type, 0) + ")" : as(a, e.type, level); };
        std::string text = test(*e.kids[0], kTernary + 1) + " ? " + arm(*e.kids[1], kTernary + 1) + " : " + arm(*e.kids[2], kTernary);
        return wrap_if(kTernary < parent || parent == kTernary + 1, text);
      }
      case EK::Paren: {
        const Expr& inner = *e.kids[0];
        if (inner.kind == EK::Paren) return expr(inner, parent);
        return "(" + as(inner, e.type, 0) + ")";
      }
      case EK::Fold:
        return fold(e, "");
      default:
        throw Unsupported{"`" + format_expr(e) + "` has no C++ yet"};
    }
  }

  // --- Statements ---

  void block(const Block& b, int depth, std::string& out) {
    for (const StmtP& s : b.stmts) stmt(*s, depth, out);
  }

  // The column at the root of a written path, a.b[c].d, or nothing if it isn't one.
  std::string root_column(const Expr& e) {
    const Expr* root = &e;
    while (root->kind == EK::Field || root->kind == EK::Index || root->kind == EK::Paren) root = root->kids[0].get();
    return root->kind == EK::Name && root->ref == Ref::Member ? cpp_name(root->text, false) : "";
  }

  void stmt(const Stmt& s, int depth, std::string& out) {
    // A region `on`'s statement, moved into its hidden rule: it reports as that `on`, which runs from its first one.
    if (reached_.flow != nullptr) {
      if (auto moved = reached_.flow->moved.find(&s); moved != reached_.flow->moved.end()) {
        const int saved = trace_node_;
        trace_node_ = moved->second.first;
        if (moved->second.second) {
          out += pad(depth) + "if (mol_trace::on) mol_trace::fire(" + std::to_string(trace_node_) + ", " + trace_object() + ");\n";
          traced_nodes_.insert(trace_node_);
        }
        stmt_body(s, depth, out);
        trace_node_ = saved;
        written_.insert(pending_writes_.begin(), pending_writes_.end());
        pending_writes_.clear();
        return;
      }
    }
    stmt_body(s, depth, out);
    written_.insert(pending_writes_.begin(), pending_writes_.end());
    pending_writes_.clear();
  }

  void stmt_body(const Stmt& s, int depth, std::string& out) {
    indent_ = depth;
    switch (s.kind) {
      case SK::Let:
        out += pad(depth) + "const " + cpp_type(s.a->type) + " " + cpp_name(s.name, in_rule_) + " = " + expr(*s.a, 0) + ";\n";
        if (reached_.probe && reached_.tools && in_fn_) out += pad(depth) + "t_.let(\"" + s.name + "\", " + std::to_string(s.span.line) + ", " + cpp_name(s.name, in_rule_) + ");\n";
        break;
      case SK::Return:
        if (reached_.probe && reached_.tools && in_fn_) out += pad(depth) + "return t_.ret(" + cpp_type(current_ret_) + "(" + as(*s.a, current_ret_, 0) + "));\n";
        else out += pad(depth) + "return " + as(*s.a, current_ret_, 0) + ";\n";
        break;
      case SK::Assign:
        if (reached_.flow != nullptr && trace_node_ >= 0) {
          traced_assign(s, depth, out);
        } else {
          out += pad(depth) + expr(*s.a, 0) + " = " + as(*s.b, s.a->type, 0) + ";\n";
        }
        pending_writes_.insert(root_column(*s.a));
        break;
      case SK::If:
        out += pad(depth) + "if (" + test(*s.a, 0) + ") {\n";
        block(s.then_block, depth + 1, out);
        indent_ = depth;
        if_tail(s, depth, out);
        break;
      case SK::Lose:
        out += pad(depth) + lose_text(s) + "\n";
        break;
      case SK::For:
        if (s.a->type != nullptr && s.a->type->kind == TK::Query) {
          // A query holds row numbers: each is made the row a `first` test or a `get` gives.
          std::string name = cpp_name(s.name, in_rule_);
          std::string rows = query_rows(*s.a);
          std::string face = query_base(*s.a);
          out += pad(depth) + "for (const size_t " + name + "at : " + rows + ") {\n";
          out += pad(depth + 1) + "const " + cpp_type(project_.types->of_decl(TK::Row, s.a->type->decl)) + " " + name + "{&" + face + ", " + name + "at};\n";
          block(s.then_block, depth + 1, out);
          out += pad(depth) + "}\n";
          break;
        }
        out += pad(depth) + "for (const auto& " + cpp_name(s.name, in_rule_) + " : " + expr(*s.a, 0) + ") {\n";
        block(s.then_block, depth + 1, out);
        out += pad(depth) + "}\n";
        break;
      case SK::Send:
        send_stmt(s, depth, out);
        break;
      case SK::Spawn:
        spawn_stmt(s, depth, out);
        break;
      case SK::End:
        if (cur_kind_ == nullptr || cur_kind_->kind != DK::Kind) throw Unsupported{"end outside a kind"};
        need_box("std::vector<size_t>", "end_" + cur_kind_->name, nullptr);
        out += pad(depth) + "out_.end_" + cur_kind_->name + ".push_back(r);\n";
        break;
    }
  }

  // A send waits in this module's outbox, and the tick hands it over next tick, in key order.
  void send_stmt(const Stmt& s, int depth, std::string& out) {
    const Type* type = project_.types->of_decl(TK::Struct, s.event);
    std::string event = cpp_type(type);
    bool to_state = s.a->ref == Ref::State;
    std::string queue = s.name + "_";
    std::string target = to_state ? "" : expr(*s.a, 0);
    need_box(to_state ? "std::vector<std::pair<int, " + event + ">>" : "std::vector<std::pair<" + cpp_type(s.a->type) + ", " + event + ">>", queue, s.event);
    std::string text = pad(depth) + "{\n" + pad(depth + 1) + event + " sent_{};\n";
    for (const FieldInit& f : s.fields) {
      for (const Param& p : s.event->params) {
        if (p.name == f.name) text += pad(depth + 1) + "sent_." + cpp_name(f.name, false) + " = " + as(*f.value, p.resolved, 0) + ";\n";
      }
    }
    if (!to_state) {
      for (const Param& p : s.event->params) {
        if (p.name == "id") text += pad(depth + 1) + "sent_.id = " + target + ";\n";
      }
    }
    for (int e : trace_edges("sends", s.name)) text += pad(depth + 1) + "if (mol_trace::on) mol_trace::sent(" + std::to_string(e) + ", sent_);\n";
    text += pad(depth + 1) + "out_." + queue + ".emplace_back(" + (to_state ? "0" : target) + ", sent_);\n" + pad(depth) + "}\n";
    out += text;
  }

  // A spawn is a row's key and `in` fields, and it starts after this tick's rules.
  void spawn_stmt(const Stmt& s, int depth, std::string& out) {
    Decl* kind = nullptr;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Kind && d->name == s.name) kind = d.get();
    }
    if (kind == nullptr) throw Unsupported{"spawns a kind in another module"};
    need_box("std::vector<" + kind->name + "New>", "spawn_" + kind->name, nullptr);
    spawned_.insert(kind->name);
    std::string text = pad(depth) + "out_.spawn_" + kind->name + ".push_back(" + kind->name + "New{";
    bool first = true;
    for (DeclP& m : kind->members) {
      if (m->kind != DK::Key && m->kind != DK::In) continue;
      for (const FieldInit& f : s.fields) {
        if (f.name == m->name) text += (first ? "" : ", ") + as(*f.value, m->vtype, 0);
      }
      first = false;
    }
    out += text + "});\n";
    if (s.event != nullptr && reached_.flow != nullptr) {
      if (const int e = trace_edge("spawns", s.event, ""); e >= 0) out += pad(depth) + "if (mol_trace::on) mol_trace::flow(" + std::to_string(e) + ");\n";
    }
  }

  void need_box(const std::string& type, const std::string& name, Decl* event) {
    uses_box_ = true;
    for (const auto& line : box_) {
      if (line.second == name) return;
    }
    box_.emplace_back(type, name);
    if (event != nullptr) world_.queues.push_back({event, name});
  }

  void if_tail(const Stmt& s, int depth, std::string& out) {
    if (!s.has_else) {
      out += pad(depth) + "}\n";
      return;
    }
    if (s.else_is_if) {
      const Stmt& next = *s.else_block.stmts[0];
      out += pad(depth) + "} else if (" + test(*next.a, 0) + ") {\n";
      block(next.then_block, depth + 1, out);
      if_tail(next, depth, out);
      return;
    }
    out += pad(depth) + "} else {\n";
    block(s.else_block, depth + 1, out);
    out += pad(depth) + "}\n";
  }

  // --- Pieces ---

  std::string source_line(const Decl& d) { return source_ + ":" + std::to_string(d.span.line); }

  void piece_const(Decl& d) {
    if (d.stub) return;
    try {
      global_ = true;
      indent_ = 0;
      bool plain = !has_call(*d.value) && !reached_.probe;
      probe_piece_ = "const " + d.name;
      std::string value = as(*d.value, d.vtype, 0);
      probe_piece_.clear();
      global_ = false;
      std::string type = cpp_type(d.vtype);
      if (reached_.tune != nullptr && reached_.tune->retuned.count(&d) != 0) {
        // A play build reads it at run time. A fresh start puts the kept value in place, or works it out again.
        bool tunable = reached_.tune->tunable.count(&d) != 0;
        std::string key = module_.name + "." + d.name;
        consts_[&d] = "// const " + d.name + ". From " + source_line(d) + (tunable ? ". Tunable: `v " + key + " VALUE` on the editor link" : ". Worked out again when a tunable it reads changes") +
                      ".\ninline " + type + " " + cpp_name(d.name, false) + " = " + value + ";\n";
        tune_values_[&d] = tunable ? "mol_tune::pick<" + type + ">(" + json_string(key) + ", " + value + ")" : value;
      } else {
        consts_[&d] = "// const " + d.name + ". From " + source_line(d) + ".\n" + (plain ? "inline constexpr " : "inline const ") + type + " " + cpp_name(d.name, false) + " = " + value + ";\n";
      }
    } catch (const Unsupported& u) {
      global_ = false;
      skip(d.span, "const " + d.name, u.reason);
    }
  }

  bool has_call(const Expr& e) {
    if (e.kind == EK::Call || e.kind == EK::Fold) return true;
    if (e.kind == EK::Name && e.ref == Ref::Const && e.decl != nullptr && consts_.count(e.decl) != 0 && consts_[e.decl].find("constexpr") == std::string::npos) return true;
    for (const ExprP& kid : e.kids) {
      if (has_call(*kid)) return true;
    }
    return false;
  }

  void piece_fn(Decl& d) {
    if (d.stub) return;
    if (d.shader) return skip(d.span, "shader " + d.name, "a shader is checked, but nothing lowers one yet");
    try {
      in_rule_ = false;
      current_ret_ = d.vtype;
      std::string ret = cpp_type(d.vtype);
      std::string params = param_list(d, false);
      std::string sig = "inline " + ret + " " + cpp_name(d.name, false) + "(" + params + ")";
      std::string body;
      probe_piece_ = "fn " + d.name;
      if (reached_.probe && reached_.tools) {
        in_fn_ = true;
        body = "  molp::Fn t_(\"" + d.name + "\", \"" + base_name(project_.files[size_t(d.span.file)].path) + "\", " + std::to_string(d.span.line) + ");\n";
        for (const Param& p : d.params) body += "  t_.arg(\"" + p.name + "\", " + cpp_name(p.name, false) + ");\n";
      }
      block(d.body, 1, body);
      in_fn_ = false;
      probe_piece_.clear();
      prototypes_ += sig + ";\n";
      fns_ += "// fn " + d.name + ". From " + source_line(d) + ".\n" + sig + " {\n" + body + "}\n\n";
      world_.costs.emplace_back("fn " + d.name, sig.size() + body.size());
    } catch (const Unsupported& u) {
      skip(d.span, "fn " + d.name, u.reason);
    }
  }

  std::string param_list(const Decl& d, bool names_stub) {
    std::string out;
    int any = 0;
    for (size_t i = 0; i < d.params.size(); i += 1) {
      const Param& p = d.params[i];
      out += i > 0 ? ", " : "";
      if (p.resolved->kind == TK::Any) {
        out += "const T" + std::to_string(any++) + "& " + cpp_name(p.name, false);
      } else {
        out += param_decl(p.resolved, cpp_name(p.name, false), p.is_mut);
      }
    }
    (void)names_stub;
    return out;
  }

  void piece_type(Decl& d) {
    try {
      need_type(d);
    } catch (const Unsupported& u) {
      skip(d.span, "type " + d.name, u.reason);
    }
  }

  void piece_face(Decl& face) {
    std::string out = "// The rows of face " + face.name + " as they stood at the end of last tick. From " + source_line(face) + ".\n";
    out += "struct " + face.name + "Face {\n";
    try {
      for (DeclP& f : face.members) out += "  std::vector<" + cpp_type(f->vtype) + "> " + cpp_name(f->name, false) + ";\n";
      if (Decl* key = face_key(face)) out += "  std::vector<" + cpp_type(key->vtype) + "> key;\n";
      faces_ += out + "  size_t count = 0;\n};\n\n";
    } catch (const Unsupported& u) {
      skip(face.span, "face " + face.name, u.reason);
    }
  }

  // The key of the kind that fills this face, which is what `s.key` and `Ships.get` read.
  Decl* face_key(Decl& face) {
    for (DeclP& d : home_[&face]->decls) {
      if (d->kind != DK::Kind) continue;
      for (DeclP& m : d->members) {
        if (m->kind != DK::Join || m->join_face != &face) continue;
        for (DeclP& k : d->members) {
          if (k->kind == DK::Key) return k.get();
        }
      }
    }
    return nullptr;
  }

  // Members of a recipe or space, each a call on a plain struct of its key.
  std::string key_fields(Decl& d) {
    std::string out;
    for (const Param& p : d.params) out += "  " + cpp_type(p.resolved) + " " + cpp_name(p.name, false) + ";\n";
    return out;
  }

  std::string level_fn(const std::string& name, const Expr& value) {
    indent_ = 1;
    return "  " + cpp_type(value.type) + " " + cpp_name(name, false) + "() const { return " + expr(value, 0) + "; }\n";
  }

  void piece_recipe(Decl& d) {
    try {
      in_recipe_ = true;
      probe_piece_ = "recipe " + d.name;
      std::string out = "// recipe " + d.name + ". From " + source_line(d) + ". A pure function of its key: identity, then levels, richest first.\n";
      out += "struct " + d.name + "_recipe {\n" + key_fields(d);
      for (DeclP& m : d.members) {
        if (m->kind == DK::Identity) out += level_fn("identity", *m->value);
      }
      for (DeclP& m : d.members) {
        if (m->kind == DK::Level && reached_.parts.count(&d) == 0) out += level_fn(m->name, *m->value);
      }
      if (has_parts(d)) out += parts_text(d);
      in_recipe_ = false;
      probe_piece_.clear();
      recipes_ += out + "};\n\n";
      world_.costs.emplace_back("recipe " + d.name, out.size());
    } catch (const Unsupported& u) {
      in_recipe_ = false;
      skip(d.span, "recipe " + d.name, u.reason);
    }
  }

  std::string enum_text(const Type* t, const std::string& value) {
    std::string names;
    for (const std::string& n : t->decl->names) names += (names.empty() ? "\"" : ", \"") + n + "\"";
    return "mol::text_of({" + names + "}, int(" + value + "))";
  }

  // One row of the manifest, with its art left as something to make.
  std::string part_row(Decl& d, Decl& m, int declared, const std::string& pad_text) {
    std::string out = pad_text + "mol::Part p;\n";
    out += pad_text + "p.base = " + cpp_string(m.name) + ";\n";
    out += pad_text + (m.key ? "p.index = int32_t(i);\n" + pad_text + "p.path = " + cpp_string(m.name) + " + std::string(\"[\") + std::to_string(i) + \"]\";\n" : "p.path = " + cpp_string(m.name) + ";\n");
    std::string number = std::to_string(declared);
    for (FieldInit& f : m.fields) {
      if (f.name == "number" && f.value) number = expr(*f.value, 0);
    }
    out += pad_text + "p.number = int32_t(" + number + ");\n";
    for (const std::string& tag : m.names) out += pad_text + "p.tags.push_back(" + cpp_string(tag) + ");\n";
    for (FieldInit& f : m.fields) {
      if (f.name == "number" || !f.value) continue;
      std::string value = expr(*f.value, 0);
      if (f.value->type->kind == TK::Enum) value = enum_text(f.value->type, value);
      else if (f.value->type->kind == TK::Text) value = "mol::text_of(" + value + ")";
      else if (is_float(f.value->type)) value = "mol::text_of(double(" + value + "))";
      else value = "mol::text_of(int64_t(" + value + "))";
      out += pad_text + "p.values.emplace_back(" + cpp_string(f.name) + ", " + value + ");\n";
    }
    if (m.target) {
      std::string path = format_expr(*m.target);
      bool named = false;
      for (DeclP& other : d.members) named = named || (other->kind == DK::Part && other->name == path);
      if (named) {
        out += pad_text + "p.parent_path = " + cpp_string(path) + ";\n";
        for (DeclP& other : d.members) {
          if (other->kind != DK::Part || other->name != path) continue;
          for (FieldInit& f : other->fields) {
            if (f.name == "number" && f.value) out += pad_text + "p.parent = int32_t(" + expr(*f.value, 0) + ");\n";
          }
        }
      } else {
        out += pad_text + "p.parent = int32_t(" + expr(*m.target, 0) + ");\n";
      }
    }
    if (m.value) {
      out += pad_text + "p.make = [identity_" + std::string(m.key ? ", it" : "") + "] { return part_" + dotless(m.name) + "(identity_" + (m.key ? ", it" : "") + "); };\n";
    } else {
      FileFacts file = file_facts(project_, module_, m, problems_);
      out += pad_text + "p.kind = \"file\";\n" + pad_text + "p.size = " + std::to_string(file.size) + ";\n" + pad_text + "p.digest = " + std::to_string(file.digest) + "ull;\n";
    }
    out += pad_text + "out.push_back(std::move(p));\n";
    return out;
  }

  static std::string dotless(std::string s) {
    std::replace(s.begin(), s.end(), '.', '_');
    return s;
  }

  std::string parts_text(Decl& d) {
    const Type* id = nullptr;
    for (DeclP& m : d.members) {
      if (m->kind == DK::Identity) id = m->vtype;
    }
    std::string id_type = cpp_type(id);
    std::string fns;
    std::string rows;
    int declared = 0;
    in_part_ = true;
    for (DeclP& m : d.members) {
      if (m->kind != DK::Part) continue;
      int number = declared;
      declared += 1;
      if (!kept_part(d, *m)) continue;
      if (m->value) {
        indent_ = 1;
        std::string it = m->key ? ", " + param_decl(m->key->type->elem, "it") : "";
        fns += "  static " + cpp_type(m->value->type) + " part_" + dotless(m->name) + "(const " + id_type + "& identity_" + it + ") { return " + expr(*m->value, 0) + "; }\n";
      }
      indent_ = 2;
      if (m->key) {
        rows += "    {\n      const auto& list_ = " + expr(*m->key, 0) + ";\n      for (size_t i = 0; i < list_.size(); i += 1) {\n        const auto& it = list_[i];\n";
        rows += part_row(d, *m, number, "        ") + "      }\n    }\n";
      } else {
        rows += "    {\n" + part_row(d, *m, number, "      ") + "    }\n";
      }
    }
    in_part_ = false;
    std::string out = fns;
    out += "  // Every part, with its art not built yet. Identity always runs, so a part alone is the same bits.\n";
    out += "  static std::vector<mol::Part> rows(const " + id_type + "& identity_) {\n    std::vector<mol::Part> out;\n" + rows + "    return out;\n  }\n";
    out += "  std::vector<mol::Part> parts(const mol::Select& select = {}) const { return mol::finish(rows(identity()), select, true); }\n";
    if (reached_.parts.count(&d) == 0) {
      std::string key_type;
      std::string key;
      for (Param& p : d.params) {
        key_type += (key_type.empty() ? "" : ", ") + cpp_type(p.resolved);
        key += (key.empty() ? "" : ", ") + cpp_name(p.name, false);
      }
      out += "  // The same key gives the same pointer, so a fleet of one ship holds one ship's art.\n";
      out += "  std::shared_ptr<const std::vector<mol::Part>> shared() const {\n    static mol::Shared<std::tuple<" + key_type + ">, std::vector<mol::Part>> held;\n";
      out += "    return held.get({" + key + "}, [&] { return parts(); });\n  }\n";
    }
    return out;
  }

  // A `show` line, as a function of whatever it leaves open.
  void piece_entry(Decl& d) {
    Decl& recipe = *d.entry_recipe;
    int number = entries_++;
    std::string name = "show_" + std::to_string(number);
    try {
      if (d.entry_tail == "anim" || d.entry_tail == "sound") throw Unsupported{"`." + d.entry_tail + "` is reserved, and nothing in this slice has one"};
      std::string type = decl_type_name_any(recipe) + "_recipe";
      std::string open;
      std::string body;
      std::string args;
      std::string close;
      int depth = 1;
      for (size_t i = 0; i < recipe.params.size(); i += 1) {
        Param& p = recipe.params[i];
        std::string pname = cpp_name(p.name, false);
        args += (i > 0 ? ", " : "");
        if (d.entry_each[i]) {
          std::string en = cpp_type(p.resolved);
          body += pad(depth) + "for (" + en + " " + pname + " : {";
          for (size_t n = 0; n < p.resolved->decl->names.size(); n += 1) body += (n > 0 ? ", " : "") + en + "::" + p.resolved->decl->names[n];
          body += "}) {\n";
          close = pad(depth) + "}\n" + close;
          depth += 1;
          args += pname;
        } else if (d.entry_args[i] != nullptr) {
          args += as(*d.entry_args[i], p.resolved, 0);
        } else if (p.fallback) {
          args += as(*p.fallback, p.resolved, 0);
        } else {
          open += (open.empty() ? "" : ", ") + param_decl(p.resolved, pname);
          args += pname;
        }
      }
      if (d.entry_tail == "rule" || (d.entry_tail == "var" && d.entry_tail_name != "health")) {
        rules_note_ += "// show line " + std::to_string(d.span.line) + " asks for " + d.entry_tail + " " + d.entry_tail_name + ", which is here.\n";
        return;
      }
      std::string select = "mol::Select s;\n";
      if (!d.entry_path.empty()) {
        select += "  s.path = " + cpp_string(d.entry_path[0]) + ";\n";
        if (d.entry_tag) select += "  s.tag = true;\n";
        if (d.entry_path.size() > 1) select += "  s.value_name = " + cpp_string(d.entry_path[1]) + ";\n  s.value = " + cpp_string(d.entry_path[2]) + ";\n";
      }
      if (d.entry_index != nullptr) select += "  s.index = int32_t(" + expr(*d.entry_index, 0) + ");\n";
      if (d.entry_tail == "var" && d.entry_tail_name == "health") {
        uses_part_health_ = true;
        entries_text_ += "// " + format_header(d) + "\ninline std::vector<mol::Part> " + name + "(" + open + ") {\n  " + select + "  const " + type + " r{" + args + "};\n  return mol::finish(" + type + "::rows(r.identity()), s, false);\n}\n\n";
        return;
      }
      entries_text_ += "// " + format_header(d) + "\ninline std::vector<mol::Part> " + name + "(" + open + ") {\n  " + select + "  std::vector<mol::Part> out;\n";
      entries_text_ += body + pad(depth) + "{ auto got = " + type + "{" + args + "}.parts(s); out.insert(out.end(), got.begin(), got.end()); }\n" + close + "  return out;\n}\n\n";
    } catch (const Unsupported& u) {
      skip(d.span, "show line", u.reason);
    }
  }

  std::string decl_type_name_any(const Decl& d) {
    auto it = home_.find(&d);
    if (it == home_.end()) throw Unsupported{"`" + d.name + "` isn't top level"};
    uses(it->second);
    return it->second == &module_ ? d.name : namespace_of(it->second->name) + "::" + d.name;
  }

  void piece_space(Decl& d) {
    try {
      std::string out = "// space " + d.name + ". From " + source_line(d) + ". The engine picks the cells, and only those near what's looking exist.\n";
      out += "struct " + d.name + "_space {\n" + key_fields(d);
      for (DeclP& m : d.members) {
        if (m->kind == DK::Keep) {
          for (const KeepLimit& limit : m->keeps) out += "  static constexpr int32_t keep_" + limit.target + " = " + limit.count + ";\n";
        }
      }
      for (DeclP& m : d.members) {
        if (m->kind == DK::Cells) out += level_fn("cells", *m->value);
        if (m->kind == DK::Level) out += level_fn(m->name, *m->value);
        if (m->kind == DK::Item) {
          std::string params;
          for (size_t i = 0; i < m->params.size(); i += 1) params += (i > 0 ? ", " : "") + param_decl(m->params[i].resolved, cpp_name(m->params[i].name, false));
          indent_ = 1;
          out += "  " + cpp_type(m->value->type) + " " + cpp_name(m->name, false) + "(" + params + ") const { return " + expr(*m->value, 0) + "; }\n";
        }
      }
      recipes_ += out + "};\n\n";
    } catch (const Unsupported& u) {
      skip(d.span, "space " + d.name, u.reason);
    }
  }

  void piece_kind(Decl& kind) {
    std::string table = kind.name + "s";
    bool only = reached_.partial.count(&kind) != 0;
    for (DeclP& m : kind.members) {
      if (only && !kept(*m)) continue;
      if (only && m->kind == DK::Var) {
        cur_kind_ = &kind;
        start_row();
        column(m->name, m->vtype);
        finish_row(table);
        in_rule_ = false;
        continue;
      }
      if (m->kind == DK::Rule) {
        piece_rule(kind, *m, table);
        continue;
      }
      if (m->kind == DK::Join) {
        piece_join(kind, *m, table);
        continue;
      }
      if (m->kind == DK::Always) continue;
      std::string id = kind.name + "." + (m->name.empty() ? piece_header(*m) : m->name);
      if (m->kind == DK::On && !m->aside) piece_on(kind, *m, table);
      if (m->kind == DK::Home) piece_home(kind, *m, table);
      if (m->kind == DK::SpawnEach) piece_spawn_each(kind, *m, table);
    }
    if (!only) {
      if (reached_.tools) piece_columns(kind, table);
      piece_draws(kind, table);
      piece_spawn(kind, table);
      if (std::find(table_order_.begin(), table_order_.end(), table) == table_order_.end()) table_order_.push_back(table);
      if (reached_.tools) piece_lets(kind, table);
    }
    piece_always_lines(kind, table, only);
  }

  // `home name(f) = value` is what a row answers for whoever has it as home. It reads the row, so a host asks by table and row.
  void piece_home(Decl& kind, Decl& m, const std::string& table) {
    std::string id = kind.name + "." + m.name;
    cur_kind_ = &kind;
    try {
      start_row();
      Decl* stub = m.home_stub;
      if (stub == nullptr) throw Unsupported{"no `Home." + m.name + "` is declared"};
      std::string params;
      for (const Param& p : m.params) params += ", " + param_decl(p.resolved, cpp_name(p.name, true));
      indent_ = 1;
      std::string value = as(*m.value, stub->vtype, 0);
      rules_ += "// home " + m.name + ". From " + source_line(m) + ", " + id + ".\ninline " + cpp_type(stub->vtype) + " home_" + kind.name + "_" + m.name + "(const " + table + "& t" + row_params() + ", size_t r" + params + ") {\n" + prelude_ + "  return " + value + ";\n}\n\n";
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(m.span, id, u.reason);
    }
    in_rule_ = false;
  }

  // A member `spawn K each list` runs once for a row, on the first tick it's there. A column remembers that it ran.
  void piece_spawn_each(Decl& kind, Decl& m, const std::string& table) {
    std::string id = kind.name + ": " + piece_header(m);
    cur_kind_ = &kind;
    try {
      start_row();
      std::string flag = "spawned_" + m.name;
      std::string done = column(flag, project_.types->bool_type());
      Stmt one;
      one.kind = SK::Spawn;
      one.name = m.name;
      one.span = m.span;
      one.fields = std::move(m.fields);
      indent_ = 3;
      std::string list = expr(*m.value, 0);
      std::string body = pad(2) + "for (const auto& " + cpp_name("it", true) + " : " + list + ") {\n";
      spawn_stmt(one, 3, body);
      body += pad(2) + "}\n" + pad(2) + done + " = true;\n";
      m.fields = std::move(one.fields);
      std::string name = "spawn_each_" + kind.name + "_" + m.name;
      world_.rules.push_back(namespace_of(module_.name) + "::" + name + "(w." + world_name() + table + world_args() + ");");
      rules_ += "// spawn " + m.name + " each. From " + source_line(m) + ".\ninline void " + name + "(" + table + "& t" + row_params() + ") {\n  for (size_t r = 0; r < t.count; r += 1) {\n" + prelude_ + pad(2) + "if (" + done + ") continue;\n" + body + "  }\n}\n\n";
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(m.span, id, u.reason);
    }
    in_rule_ = false;
  }

  // The always lines of a kind share one row, so a let two of them read is worked out once.
  void piece_always_lines(Decl& kind, const std::string& table, bool only) {
    cur_kind_ = &kind;
    start_row();
    std::string body;
    for (DeclP& m : kind.members) {
      if (m->kind != DK::Always || (only && !kept(*m))) continue;
      std::string id = kind.name + ": " + piece_header(*m);
      try {
        indent_ = 2;
        std::string test = expr(*m->value, 0);
        body += pad(2) + "report.check(" + test + ", " + cpp_string(source_line(*m) + " always " + format_expr(*m->value)) + ", r);\n";
      } catch (const Unsupported& u) {
        skip(m->span, id, u.reason);
      }
    }
    if (!body.empty()) {
      rules_ += "// The always lines of " + kind.name + ", one row at a time. A replay runs this each tick.\n";
      rules_ += "inline void always_" + kind.name + "(const " + table + "& t, mol::Report& report" + row_params() + ") {\n  for (size_t r = 0; r < t.count; r += 1) {\n" + prelude_ + body + "  }\n}\n\n";
      world_.always.push_back("report_.table = " + cpp_string(kind.name) + "; " + namespace_of(module_.name) + "::always_" + kind.name + "(w." + world_name() + table + ", report_" + world_args() + ");");
      finish_row(table);
    }
    in_rule_ = false;
  }

  // Every stored field is a column in a tool build, read or not, and the tools see them by their real names.
  void piece_columns(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    start_row();
    WorldTable t;
    t.name = kind.name;
    t.module = module_.name;
    t.member = world_name() + table;
    for (DeclP& m : kind.members) {
      // The play view reads the same identity the row uses, without making its art.
      if (reached_.views != nullptr && m->kind == DK::Art && m->value && m->value->type && m->value->type->kind == TK::Recipe &&
          m->value->type->decl && has_parts(*m->value->type->decl)) {
        try { column(cpp_name(m->name, false), identity_of(*m)); }
        catch (const Unsupported& u) { skip(m->span, kind.name + "." + m->name, u.reason); }
      }
      if (m->kind != DK::Key && m->kind != DK::In && m->kind != DK::Var) continue;
      try {
        column(cpp_name(m->name, false), m->vtype);
        t.columns.push_back(cpp_name(m->name, false));
      } catch (const Unsupported& u) {
        skip(m->span, kind.name + "." + m->name, u.reason);
      }
    }
    finish_row(table);
    in_rule_ = false;
    world_.tables.push_back(std::move(t));
  }

  // Each let of a row, worked out from the table as it stands, for `molten why` and a snapshot's lets.
  void piece_lets(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    start_row();
    std::string body;
    for (DeclP& m : kind.members) {
      if (m->kind != DK::Let) continue;
      try {
        indent_ = 2;
        std::string value = let_read(*m);
        if (m->vtype->kind == TK::Query) value = "int64_t(" + value + ".size())";
        body += pad(2) + "v.let(" + cpp_string(m->name) + ", " + value + ");\n";
      } catch (const Unsupported&) {
        body += pad(2) + "// let " + m->name + " can't be read here.\n";
      }
    }
    if (body.find("v.let") != std::string::npos) {
      rules_ += "// Each let of " + kind.name + ", by row.\ntemplate <class V> inline void lets_" + kind.name + "(const " + table + "& t" + row_params() + ", V& v) {\n  for (size_t r = 0; r < t.count; r += 1) {\n    v.row(r);\n" + prelude_ + body + "  }\n}\n\n";
      for (WorldTable& t : world_.tables) {
        if (t.name == kind.name) t.lets = namespace_of(module_.name) + "::lets_" + kind.name + "(w." + world_name() + table + world_args() + ", v);";
      }
      finish_row(table);
    }
    in_rule_ = false;
  }


  // A stub is a call. A space or a recipe is a value the engine is handed, to pick cells or levels from. `at` is where, and a stub reads it from mol::drawn_at.
  std::string draw_line(const Decl& m) {
    const Expr& e = *m.value;
    std::string at = m.at ? as(*m.at, project_.types->vec3(), 0) : "mol::Vec3{}";
    if (e.ref == Ref::Stub) return m.at ? "mol::drawn_at = " + at + ", " + expr(e, 0) + ", mol::drawn_at = mol::Vec3{}" : expr(e, 0);
    if (e.ref == Ref::Space) return "mol::draw_space(" + decl_type_name_any(*e.decl) + "_space{" + call_args(e) + "}, " + at + ")";
    if (e.ref == Ref::Recipe) return "mol::draw_recipe(" + decl_type_name_any(*e.decl) + "_recipe{" + call_args(e) + "}, " + at + ")";
    throw Unsupported{"this draw isn't an engine call yet"};
  }

  // Draw and show are plain calls into the engine, one row at a time, off a table that doesn't change here.
  // A target's fitter decides what each level and `else` take out. This build is the whole list.
  void piece_draws(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    start_row();
    std::string body;
    for (DeclP& m : kind.members) {
      if (m->kind != DK::Draw && m->kind != DK::Show) continue;
      try {
        indent_ = 2;
        std::string cond = m->cond ? test(*m->cond, 0) : "";
        std::string line = draw_line(*m) + ";";
        if (m->else_value) line += "  // " + weight_label(line_weight(*m, kind, project_.weight_default.value)) + ", else " + format_expr(*m->else_value);
        world_.costs.emplace_back(kind.name + ": " + piece_header(*m), line.size() + cond.size());
        // A play build asks the editor's view first: its class may drop the line, and its pick takes lines out one by one.
        if (reached_.views != nullptr) cond = (cond.empty() ? "" : "(" + cond + ") && ") + view_gate(*m, m->kind == DK::Draw ? "draw" : "show", kind.name, kind.name + ": " + piece_header(*m), "r");
        body += pad(2) + (cond.empty() ? line : "if (" + cond + ") " + line) + "\n";
      } catch (const Unsupported& u) {
        skip(m->span, kind.name + ": " + piece_header(*m), u.reason);
      }
    }
    std::string pose = reached_.views != nullptr && !body.empty() ? view_pose(kind, table) : "";
    if (!body.empty()) {
      std::string params = "const " + table + "& t" + row_params();
      rules_ += "// What " + kind.name + " draws and shows.\ninline void draw_" + kind.name + "(" + params + ") {\n  for (size_t r = 0; r < t.count; r += 1) {\n" + prelude_ + body + "  }\n}\n\n";
      world_.draws.push_back(namespace_of(module_.name) + "::draw_" + kind.name + "(w." + world_name() + table + world_args() + ");");
      finish_row(table);
    }
    if (reached_.views != nullptr) reached_.views->kinds.push_back({&kind, &module_, kind.name, "kind", pose});
    in_rule_ = false;
  }

  // A play build's pose of a row, for the editor's Scene: what its first draw that says is drawn at, turned by and sized
  // as. A named `at:`, `turn:` or `scale:` says, and so does `draw ... at P`; else the first vec3 is where, and the first
  // argument whose type is a turn (a Quat, a Turn, a Rotation) is how it's turned.
  std::string view_pose(Decl& kind, const std::string& table) {
    const Expr *at = nullptr, *turn = nullptr, *scale = nullptr;
    for (DeclP& m : kind.members) {
      if ((m->kind != DK::Draw && m->kind != DK::Show) || m->value == nullptr || at != nullptr) continue;
      const Expr& e = *m->value;
      if (m->at) at = m->at.get();
      for (size_t i = 1; i < e.kids.size() && e.kind == EK::Call; i += 1) {
        const std::string named = i - 1 < e.arg_names.size() ? e.arg_names[i - 1] : "";
        const Expr* a = e.kids[i].get();
        const Type* ty = a->type;
        const std::string tname = ty != nullptr ? ty->name : "";
        if (named == "at" || (named.empty() && at == nullptr && ty != nullptr && ty->kind == TK::Vec3)) { if (at == nullptr) at = a; }
        else if (named == "turn" || named == "rot" || named == "attitude" || (named.empty() && (tname == "Quat" || tname == "Turn" || tname == "Rotation"))) { if (turn == nullptr) turn = a; }
        else if (named == "scale" || named == "size") { if (scale == nullptr) scale = a; }
      }
    }
    if (at == nullptr && turn == nullptr && scale == nullptr) return "";
    std::string kept = prelude_;
    auto kept_lets = hoisted_;
    prelude_.clear(), hoisted_.clear();
    std::string fill;
    try {
      indent_ = 1;
      if (at != nullptr) fill += "  sink.pos(" + (at->type != nullptr && at->type->kind == TK::Vec3 ? expr(*at, 0) : as(*at, project_.types->vec3(), 0)) + ");\n";
      if (turn != nullptr) fill += "  sink.rot(" + expr(*turn, 0) + ");\n";
      if (scale != nullptr) fill += "  sink.scale(" + expr(*scale, 0) + ");\n";
    } catch (const Unsupported&) {
      fill.clear();
    }
    const std::string lets = prelude_;
    prelude_ = kept, hoisted_ = kept_lets;
    if (fill.empty()) return "";
    rules_ += "// Where a row of " + kind.name + " is drawn, for the editor's Scene: a play build's. The sink writes each as JSON.\ntemplate <class Sink> inline void view_pose_" + kind.name + "(const " + table + "& t" + row_params() +
              ", size_t r, Sink& sink) {\n" + lets + fill + "}\n\n";
    return namespace_of(module_.name) + "::view_pose_" + kind.name + "(w." + world_name() + table + world_args() + ", r, sink)";
  }

  // A screen is plain lines into the engine's `ui`, off its module's state. A button names a state action and its whole-number arguments, so
  // a click and a replay's input land in the same place. A list's each line walks; its rows and buttons sit inside the loop.
  void piece_screen(Decl& screen) {
    if (world_.ui) return piece_screen_ui(screen);
    Decl* state = nullptr;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::State && state == nullptr) state = d.get();
    }
    try {
      if (state == nullptr) throw Unsupported{"a screen reads its module's state"};
      for (DeclP& m : screen.members) {
        if (m->kind == DK::Let || m->kind == DK::Var || m->kind == DK::Action) throw Unsupported{"a screen's own let, var and action: put them on the state"};
      }
      std::string table = state->name + "s";
      start_row();
      cur_kind_ = state;
      indent_ = 1;
      std::string body = screen_lines(screen, 1);
      std::string guard = screen.cond ? pad(1) + "if (!(" + test(*screen.cond, 0) + ")) return;\n" : "";
      if (reached_.views != nullptr) {
        guard += pad(1) + "if (!" + view_gate(screen, "screen", state->name, screen.name, "0") + ") return;\n";
        // And whether it shows, for the editor's `P`: its `when`, with only the lets that reads.
        std::string shows = "true";
        std::string kept = prelude_;
        auto kept_lets = hoisted_;
        prelude_.clear(), hoisted_.clear();
        if (screen.cond) shows = test(*screen.cond, 0);
        rules_ += "// Whether the screen " + screen.name + " shows: a play build's place.\ninline bool shows_" + screen.name + "(const " + table + "& t" + row_params() + ") {\n  const size_t r = 0;\n  (void)r;\n" + prelude_ + "  return " + shows + ";\n}\n\n";
        reached_.views->places.push_back({&screen, &module_, screen.name, "menu", screen.cond ? format_expr(*screen.cond) : "", namespace_of(module_.name) + "::shows_" + screen.name + "(w." + world_name() + table + world_args() + ")"});
        prelude_ = kept, hoisted_ = kept_lets;
      }
      rules_ += "// What the screen " + screen.name + " shows. From " + source_line(screen) + ".\ninline void screen_" + screen.name + "(const " + table + "& t" + row_params() + ") {\n  const size_t r = 0;\n" + prelude_ + guard + body + "}\n\n";
      world_.draws.push_back(namespace_of(module_.name) + "::screen_" + screen.name + "(w." + world_name() + table + world_args() + ");");
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(screen.span, "screen " + screen.name, u.reason);
    }
    in_rule_ = false;
  }

  // The game's theme, as lines setting mol_ui::Theme `t` (M17).
  void piece_theme(Decl& theme) {
    for (DeclP& m : theme.members) {
      if (m->kind == DK::Style && ui_key(m->name) >= 0) world_.ui_theme += "  t.v[" + std::to_string(ui_key(m->name)) + "] = " + format_expr(*m->value) + ";  // " + m->name + "\n";
    }
    world_.ui_kit = ui_kit_call_cpp(theme);
  }

  // A screen on the UI layer (M17): it builds its ScreenDoc into `ui` each frame, in the layer's own pass after the
  // world's. Its ids are SCREEN.PATH, a row's with its key in brackets, so focus stays on a row as the list changes.
  void piece_screen_ui(Decl& screen) {
    Decl* state = nullptr;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::State && state == nullptr) state = d.get();
    }
    try {
      if (state == nullptr) throw Unsupported{"a screen reads its module's state"};
      for (DeclP& m : screen.members) {
        if (m->kind == DK::Let || m->kind == DK::Var || m->kind == DK::Action || m->kind == DK::Tabs) throw Unsupported{"a screen's own let, var, action and tabs: put them on the state"};
      }
      std::string table = state->name + "s";
      start_row();
      cur_kind_ = state;
      indent_ = 1;
      const int target = screen.ui_on == "world" ? 1 : screen.ui_on == "panel" ? 2 : 0;
      std::string at = "0, 0, 0";
      if (screen.at) {
        std::string v = expr(*screen.at, 0);
        at = "double((" + v + ").x), double((" + v + ").y), double((" + v + ").z)";
      }
      std::string width = screen.width ? "double(" + expr(*screen.width, 0) + ")" : "0";
      std::string open = pad(1) + "ui.screen(" + cpp_string(screen.name) + ", mol_ui::Target(" + std::to_string(target) + "), mol_ui::Anchor(" + std::to_string(ui_anchor(screen.ui_anchor)) + "), " +
                         cpp_string(unquoted(screen.ui_panel)) + ", " + at + ", " + width + ", " + (screen.size_w.empty() ? "0" : screen.size_w) + ", " + (screen.size_h.empty() ? "0" : screen.size_h) + ");\n";
      std::string body = ui_lines(screen, cpp_string(screen.name), 1);
      std::string guard = screen.cond ? pad(1) + "if (!(" + test(*screen.cond, 0) + ")) return;\n" : "";
      if (reached_.views != nullptr) guard += pad(1) + "if (!" + view_gate(screen, "screen", state->name, screen.name, "0") + ") return;\n";
      rules_ += "// The screen " + screen.name + " on the UI layer. From " + source_line(screen) + ".\ninline void ui_screen_" + screen.name + "(const " + table + "& t" + row_params() +
                ", mol_ui::Layer& ui) {\n  const size_t r = 0;\n  (void)r;\n" + prelude_ + guard + open + body + pad(1) + "ui.end_screen();\n}\n\n";
      world_.ui_draws.push_back(namespace_of(module_.name) + "::ui_screen_" + screen.name + "(w." + world_name() + table + world_args() + ", ui);");
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(screen.span, "screen " + screen.name, u.reason);
    }
    in_rule_ = false;
  }

  // A button's or `on` line's action, and its arguments as JSON with their parameter names: what a press fires.
  std::pair<std::string, std::string> ui_action(Decl& m) {
    if (m.target || m.value->kind != EK::Call || m.value->kids[0]->kind != EK::Field || m.ui_action == nullptr) throw Unsupported{"a button calls a state's action: `button \"Buy\" = game.buy(1)`"};
    // std::string("{\"by\":") + mol_ui::number(double(1)) + "}": the names as the action has them, so do_action reads them.
    std::string json, text = "{";
    for (size_t i = 1; i < m.value->kids.size(); i += 1) {
      text += std::string(i > 1 ? "," : "") + "\"" + m.ui_action->params[i - 1].name + "\":";
      json += (json.empty() ? "std::string(" + cpp_string(text) + ")" : " + " + cpp_string(text)) + " + mol_ui::number(double(" + expr(*m.value->kids[i], 0) + "))";
      text.clear();
    }
    json = json.empty() ? "std::string(\"{}\")" : json + " + \"}\"";
    return {cpp_string(format_expr(*m.value->kids[0])), json};
  }

  std::string ui_lines(Decl& holder, const std::string& id, int depth) {
    std::string out;
    indent_ = depth;
    size_t index = 0;
    for (DeclP& m : holder.members) {
      std::string type = ui_type(*m);
      std::string me = id.front() == '"' && id.back() == '"' && id.find("\" + ") == std::string::npos ? id.substr(0, id.size() - 1) + "." + ui_part(*m, index) + "\""
                                                                                                    : id + " + \"." + ui_part(*m, index) + "\"";
      if (!type.empty() || m->kind == DK::Column) index += 1;
      std::string line;
      switch (m->kind) {
        case DK::Title:
        case DK::Note:
        case DK::Text:
        case DK::Alert:
          line = pad(depth) + "ui.text(mol_ui::" + type + ", " + me + ", mol::shown(" + expr(*m->value, 0) + "));\n";
          break;
        case DK::Column:
          line = pad(depth) + "ui.text(mol_ui::CELL, " + me + ", mol::shown(" + expr(*m->value, 0) + "), " + cpp_string(unquoted(m->label)) + ");\n";
          break;
        case DK::Style:
          line = pad(depth) + "ui.style(mol_ui::Key(" + std::to_string(ui_key(m->name)) + "), " + format_expr(*m->value) + ");\n";
          break;
        case DK::UiOn: {
          auto [action, value] = ui_action(*m);
          line = pad(depth) + "ui.on(mol_ui::Input(" + std::to_string(ui_input(m->name)) + "), " + action + ", " + value + ");\n";
          break;
        }
        case DK::Button: {
          auto [action, value] = ui_action(*m);
          std::string off = m->off ? test(*m->off, 0) : "false";
          line = pad(depth) + "ui.button(mol_ui::BUTTON, " + me + ", " + cpp_string(unquoted(m->label)) + ", !(" + off + "), " + (m->back ? "true" : "false") + ", " + action + ", " + value + ");\n";
          break;
        }
        case DK::Table:
        case DK::List: {
          if (m->cut_none) break;
          Decl* each = nullptr;
          for (DeclP& k : m->members) {
            if (k->kind == DK::Each) each = k.get();
          }
          int inner = depth + (m->cond ? 1 : 0);
          std::string rows;
          if (each != nullptr) {
            std::string row_id = "(std::string(" + me + ") + \"[\" + mol::shown(" + expr(*each->key, 0) + ") + \"]\")";
            // The key reads the row's name, so it's worked out inside the loop.
            rows = pad(inner + 1) + "for (const auto& " + cpp_name(each->bind, in_rule_) + " : " + expr(*each->value, 0) + ") {\n";
            std::string cells = ui_lines(*m, row_id, inner + 2);
            rows += pad(inner + 2) + "ui.open(mol_ui::ROW, " + row_id + ");\n" + cells + pad(inner + 2) + "ui.close();\n" + pad(inner + 1) + "}\n";
          } else {
            rows = ui_lines(*m, me, inner + 1);
          }
          line = pad(inner) + "ui.open(mol_ui::" + type + ", " + me + ");\n" + rows + pad(inner) + "ui.close();\n";
          if (m->cond) line = pad(depth) + "if (" + test(*m->cond, 0) + ") {\n" + line + pad(depth) + "}\n";
          indent_ = depth;
          break;
        }
        case DK::Widget: {
          const std::string& w = m->name;
          if (w == "bar") {
            line = pad(depth) + "ui.bar(" + me + ", " + cpp_string(unquoted(m->label)) + ", double(" + expr(*m->value, 0) + "), double(" + expr(*m->target, 0) + "));\n";
          } else if (w == "slot") {
            auto [action, value] = ui_action(*m);
            std::string off = m->off ? test(*m->off, 0) : "false";
            line = pad(depth) + "ui.button(mol_ui::SLOT, " + me + ", " + cpp_string(unquoted(m->label)) + ", !(" + off + "), " + (m->back ? "true" : "false") + ", " + action + ", " + value + ");\n";
          } else if (w == "subtitle" || w == "tooltip") {
            line = pad(depth) + "ui.text(mol_ui::" + type + ", " + me + ", mol::shown(" + expr(*m->value, 0) + "));\n";
          } else if (w == "chat") {
            line = pad(depth) + "ui.open(mol_ui::CHAT, " + me + ", " + (m->count.empty() ? "0" : m->count) + ");\n" + pad(depth) + "for (const auto& line_ : " + expr(*m->value, 0) + ") ui.text(mol_ui::LINE, std::string(" + me + ") + \".line\", mol::shown(line_));\n" + pad(depth) + "ui.close();\n";
          } else {
            int inner = depth + (m->cond ? 1 : 0);
            std::string kids = ui_lines(*m, me, inner + 1);
            line = pad(inner) + "ui.open(mol_ui::" + type + ", " + me + ", " + (m->count.empty() ? "0" : m->count) + ");\n" + kids + pad(inner) + "ui.close();\n";
            if (m->cond) line = pad(depth) + "if (" + test(*m->cond, 0) + ") {\n" + line + pad(depth) + "}\n";
            indent_ = depth;
          }
          break;
        }
        default: break;
      }
      out += line;
    }
    return out;
  }

  // `mol_view::on(ID, ROW)`, and the line it names, for views.cpp to write molten_view.hpp from.
  std::string view_gate(const Decl& d, const char* what, const std::string& table, const std::string& path, const char* row) {
    reached_.views->lines.push_back({&d, &module_, what, table, path});
    return "mol_view::on(" + std::to_string(reached_.views->lines.size() - 1) + ", " + row + ")";
  }

  static std::string unquoted(const std::string& s) { return s.size() >= 2 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s; }
  std::string screen_call(const char* name, const std::string& args) { return std::string("stubs::ui::") + name + "(" + args + ");\n"; }

  std::string screen_lines(Decl& holder, int depth) {
    std::string out;
    indent_ = depth;
    for (DeclP& m : holder.members) {
      switch (m->kind) {
        case DK::Title: out += pad(depth) + screen_call("title", expr(*m->value, 0)); break;
        case DK::Note: out += pad(depth) + screen_call("note", expr(*m->value, 0)); break;
        case DK::Text:
          out += pad(depth) + screen_call("line", expr(*m->value, 0));
          if (holder.kind == DK::Screen) out += pad(depth) + screen_call("row", "");
          break;
        case DK::Alert: out += pad(depth) + screen_call("alert", expr(*m->value, 0)); break;
        case DK::Column: out += pad(depth) + screen_call("cell", cpp_string(unquoted(m->label)) + ", mol::shown(" + expr(*m->value, 0) + ")"); break;
        case DK::Button: {
          if (m->target || m->value->kind != EK::Call || m->value->kids[0]->kind != EK::Field) throw Unsupported{"a button calls a state's action: `button \"Buy\" = game.buy(1)`"};
          std::string args = "{";
          for (size_t i = 1; i < m->value->kids.size(); i += 1) args += (i > 1 ? ", " : "") + std::string("double(") + expr(*m->value->kids[i], 0) + ")";
          std::string off = m->off ? test(*m->off, 0) : "false";
          out += pad(depth) + screen_call("button", cpp_string(unquoted(m->label)) + ", !(" + off + "), " + cpp_string(format_expr(*m->value->kids[0])) + ", " + args + "}");
          if (holder.kind == DK::Screen) out += pad(depth) + screen_call("row", "");
          break;
        }
        case DK::Table:
        case DK::List: {
          std::string inner, head;
          for (DeclP& k : m->members) {
            if (k->kind != DK::Each) continue;
            head = "for (const auto& " + cpp_name(k->bind, in_rule_) + " : " + expr(*k->value, 0) + ") {\n";
          }
          inner = screen_lines(*m, depth + (m->cond ? 2 : 1));
          std::string row = screen_call("row", "");
          if (m->cond) out += pad(depth) + "if (" + test(*m->cond, 0) + ") {\n" + pad(depth + 1) + head + inner + pad(depth + 2) + row + pad(depth + 1) + "}\n" + pad(depth) + "}\n";
          else out += pad(depth) + head + inner + pad(depth + 1) + row + pad(depth) + "}\n";
          indent_ = depth;
          break;
        }
        default: break;
      }
    }
    return out;
  }

  static bool has_column(const std::vector<std::pair<std::string, std::string>>& columns, const std::string& name) {
    return std::find_if(columns.begin(), columns.end(), [&](const auto& c) { return c.first == name; }) != columns.end();
  }

  // Starts one row: its key and `in` fields, then its art, then each var from its start value.
  // A start value can read a column nothing else does, so this runs until the columns stop growing.
  void piece_spawn(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    std::string id = "spawn " + kind.name;
    bool state = kind.kind == DK::State;
    try {
      std::string fields;
      for (DeclP& m : kind.members) {
        if (m->kind == DK::Key || m->kind == DK::In) fields += "  " + cpp_type(m->vtype) + " " + cpp_name(m->name, false) + "{};\n";
        if (kind.behaviour && m->kind == DK::Var) fields += "  " + cpp_type(m->vtype) + " " + cpp_name(m->name, false) + "{};\n  bool mol_override_" + m->name + " = false;\n";
      }
      std::string body;
      for (int pass = 0; pass < 8; pass += 1) {
        start_row();
        auto& columns = tables_[table];
        size_t before = columns.size();
        std::string inputs, arts, vars;
        for (DeclP& m : kind.members) {
          std::string name = cpp_name(m->name, false);
          if ((m->kind == DK::Key || m->kind == DK::In) && has_column(columns, name)) inputs += "  t." + name + ".push_back(n." + name + ");\n";
          if (m->kind == DK::Art) {
            std::string made;
            for (const auto& c : std::vector<std::pair<std::string, std::string>>(columns)) {
              bool whole = c.first == name;
              bool field = c.first.rfind(name + "_", 0) == 0 && art_fields_.count(c.first) != 0;
              if (!whole && !field) continue;
              if (made.empty()) {
                if (m->value->type == nullptr || m->value->type->kind != TK::Recipe) throw Unsupported{"art `" + m->name + "` isn't from a recipe"};
                indent_ = 1;
                made = name + "_art_";
                if (reached_.probe && reached_.tools) arts += "  molp::spawn(\"" + kind.name + "\", \"" + kind.name + "." + m->name + "\", r);\n";
                arts += "  const auto " + made + " = " + decl_type_name_any(*m->value->type->decl) + "_recipe{" + call_args(*m->value) + "}.identity();\n";
                if (reached_.probe && reached_.tools) arts += "  molp::stop();\n";
              }
              arts += "  t." + c.first + ".push_back(" + made + (whole ? "" : art_fields_[c.first]) + ");\n";
            }
          }
          if (m->kind == DK::SpawnEach && has_column(columns, "spawned_" + m->name)) inputs += "  t.spawned_" + m->name + ".push_back(false);\n";
          if (m->kind == DK::Var && has_column(columns, name)) {
            indent_ = 1;
            std::string initial = as(*m->value, m->vtype, 0);
            if (kind.behaviour) initial = "n.mol_override_" + m->name + " ? n." + name + " : " + initial;
            vars += "  t." + name + ".push_back(" + initial + ");\n";
          }
        }
        if (!rule_faces_.empty() || uses_tick_) throw Unsupported{"a start value reads the running game"};
        finish_row(table);
        body = inputs + arts + prelude_ + vars;
        if (tables_[table].size() == before) break;
      }
      std::string walk;
      if (reached_.tools && !state) {
        walk = "template <class V> void mol_fields(" + kind.name + "New& s, V& v) {\n";
        for (DeclP& m : kind.members) {
          if (m->kind == DK::Key || m->kind == DK::In) walk += "  v.field(" + cpp_string(m->name) + ", s." + cpp_name(m->name, false) + ");\n";
          if (kind.behaviour && m->kind == DK::Var) walk += "  v.field(" + cpp_string(m->name) + ", s." + cpp_name(m->name, false) + ");\n  v.field(" + cpp_string("mol_override_" + m->name) + ", s.mol_override_" + m->name + ");\n";
        }
        walk += "}\n\n";
      }
      news_ += state ? "" : "// What a spawn of " + kind.name + " gives.\nstruct " + kind.name + "New {\n" + fields + "};\n\n" + walk;
      spawns_ += "// Starts a row of " + kind.name + ".\ninline void spawn_" + kind.name + "(" + table + "& t" + (state ? "" : ", const " + kind.name + "New& n") + ") {\n  const size_t r = t.count;\n  (void)r;\n" + body + "  t.count += 1;\n}\n\n";
      if (!state) {
        (kind.behaviour ? world_.attachments : world_.spawns).push_back({kind.name, namespace_of(module_.name) + "::" + kind.name + "New n{};\n    mol::from_json(j, n);\n    " + namespace_of(module_.name) + "::spawn_" + kind.name + "(w." + world_name() + table + ", n);"});
        if (std::string entry = level_kind_cpp(kind); !entry.empty()) world_.level_kinds.push_back(entry);
        if (std::string takes = level_kind_takes_cpp(kind); !takes.empty()) world_.level_takes.push_back(takes);
      }
      if (state) world_.start.push_back(namespace_of(module_.name) + "::spawn_" + kind.name + "(w." + world_name() + table + ");");
    } catch (const Unsupported& u) {
      if (state || kind.behaviour || spawned_.count(kind.name) != 0) skip(kind.span, id, u.reason);
      else cuts_note_ += "// No spawn_" + kind.name + ": " + u.reason + ".\n";
    }
    in_rule_ = false;
  }

  // After the rules: rows that ended go, keeping their order, then rows spawned this tick start.
  void piece_apply(Decl& kind, const std::string& table) {
    bool ends = false;
    bool spawns = false;
    for (const auto& line : box_) {
      ends = ends || line.second == "end_" + kind.name;
      spawns = spawns || line.second == "spawn_" + kind.name;
    }
    if (!ends && !spawns) return;
    std::string out = "// Who ended and who started this tick, in " + kind.name + ".\ninline void apply_" + kind.name + "(" + table + "& t, Outbox& out_) {\n";
    if (ends) {
      out += "  mol::settle_ends(out_.end_" + kind.name + ");\n";
      for (const auto& c : tables_[table]) out += "  mol::erase_rows(t." + c.first + ", out_.end_" + kind.name + ");\n";
      out += "  t.count -= out_.end_" + kind.name + ".size();\n  out_.end_" + kind.name + ".clear();\n";
    }
    if (spawns) out += "  for (const auto& n : out_.spawn_" + kind.name + ") spawn_" + kind.name + "(t, n);\n  out_.spawn_" + kind.name + ".clear();\n";
    spawns_ += out + "}\n\n";
    world_.apply.push_back(namespace_of(module_.name) + "::apply_" + kind.name + "(w." + world_name() + table + ", w." + world_name() + "out);");
  }

  // Shared state is one row: the same fields, equations and events as a kind, with no key.
  void piece_state(Decl& state) {
    std::string table = state.name + "s";
    cur_kind_ = &state;
    for (DeclP& m : state.members) {
      if (m->kind == DK::On && !m->aside) piece_on(state, *m, table);
      if (m->kind == DK::Action) piece_action(state, *m, table);
      if (m->kind == DK::Pause) piece_pause(state, *m, table);
      if (m->kind == DK::Rule) piece_rule(state, *m, table);
    }
    if (reached_.tools) piece_columns(state, table);
    if (reached_.views != nullptr) reached_.views->kinds.push_back({&state, &module_, state.name, "state", ""});
    // A play build's scenes: each value of each enum var the state keeps, for the editor's `P`.
    for (DeclP& m : state.members) {
      if (reached_.views == nullptr || !reached_.tools || m->kind != DK::Var || m->vtype == nullptr || m->vtype->kind != TK::Enum || m->vtype->decl == nullptr) continue;
      const std::vector<std::string>& names = m->vtype->decl->names;
      for (size_t i = 0; i < names.size(); i += 1) {
        const std::string name = state.name + "." + m->name + " == " + names[i];
        reached_.views->places.push_back({m.get(), &module_, name, "scene", name, "int(w." + world_name() + table + "." + cpp_name(m->name, false) + "[0]) == " + std::to_string(i)});
      }
    }
    for (DeclP& m : state.members) {
      if (m->kind == DK::Var && !m->save.empty() && !world_.saves.empty() && world_.saves[0].store != m->save.substr(1, m->save.size() - 2)) skip(m->span, state.name + "." + m->name, "a module saves to one name so far");
      else if (m->kind == DK::Var && !m->save.empty()) world_.saves.push_back({m->save.substr(1, m->save.size() - 2), m->name, "w." + world_name() + table + "." + cpp_name(m->name, false) + "[0]"});
    }
    piece_spawn(state, table);
    if (std::find(table_order_.begin(), table_order_.end(), table) == table_order_.end()) table_order_.push_back(table);
    if (reached_.tools) piece_lets(state, table);
  }

  void piece_action(Decl& state, Decl& action, const std::string& table) {
    std::string id = state.name + ".action " + action.name;
    try {
      start_row();
      cur_kind_ = &state;
      std::string params = table + "& t";
      for (Param& p : action.params) params += ", " + param_decl(p.resolved, cpp_name(p.name, true));
      std::string body;
      trace_node_ = trace_node_of(action);
      block(action.body, 1, body);
      params += row_params();
      std::string hook;
      if (trace_node_ >= 0) {
        hook = "  if (mol_trace::on) mol_trace::run(" + std::to_string(trace_node_) + ", " + trace_object() + ");\n";
        traced_nodes_.insert(trace_node_);
      }
      trace_node_ = -1;
      rules_ += "// action " + action.name + ". From " + source_line(action) + ": the host calls this.\ninline void action_" + action.name + "(" + params + ") {\n  const size_t r = 0;\n" + hook + prelude_ + body + "}\n\n";
      {
        std::string call, args;
        qualify_ = true;
        for (Param& p : action.params) {
          call += cpp_type(p.resolved) + " " + cpp_name(p.name, true) + "{};\n    mol::from_json(j.at(" + cpp_string(p.name) + "), " + cpp_name(p.name, true) + ");\n    ";
          args += ", " + cpp_name(p.name, true);
        }
        qualify_ = false;
        world_.actions.push_back({state.name + "." + action.name, call + namespace_of(module_.name) + "::action_" + action.name + "(w." + world_name() + table + args + world_args() + ");"});
      }
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(action.span, id, u.reason);
    }
    trace_node_ = -1;
    in_rule_ = false;
  }

  void piece_pause(Decl& state, Decl& pause, const std::string& table) {
    try {
      start_row();
      cur_kind_ = &state;
      indent_ = 1;
      std::string cond = test(*pause.cond, 0);
      rules_ += "// Whether the sim stands still. From " + source_line(pause) + ".\ninline bool paused_" + state.name + "(const " + table + "& t" + row_params() + ") {\n  const size_t r = 0;\n" + prelude_ + "  return " + cond + ";\n}\n\n";
      world_.pauses.push_back(namespace_of(module_.name) + "::paused_" + state.name + "(w." + world_name() + table + world_args() + ")");
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(pause.span, state.name + ".pause", u.reason);
    }
    in_rule_ = false;
  }

  void fill_world() {
    std::string ns = namespace_of(module_.name);
    for (const std::string& table : table_order_) {
      world_.members.push_back(ns + "::" + table + " " + world_name() + table + ";");
      std::vector<std::string> columns;
      for (const auto& c : tables_[table]) columns.push_back(c.first);
      columns.push_back("count");
      world_.walk.emplace_back(world_name() + table, columns);
    }
    if (!box_.empty()) {
      world_.box = ns + "::Outbox";
      world_.box_name = world_name();
      world_.members.push_back(ns + "::Outbox " + world_name() + "in;");
      world_.members.push_back(ns + "::Outbox " + world_name() + "out;");
      std::vector<std::string> lists;
      for (const auto& line : box_) lists.push_back(line.second);
      world_.walk.emplace_back(world_name() + "in", lists);
      world_.walk.emplace_back(world_name() + "out", lists);
    }
  }

  // An event's handler for one row, called with the event. The tick calls it, from the queue, next tick.
  void piece_on(Decl& kind, Decl& on, const std::string& table) {
    std::string id = kind.name + ".on " + on.name;
    cur_kind_ = &kind;
    try {
      start_row();
      std::string event = cpp_type(on.params[0].resolved);
      std::string body;
      probe_piece_ = id;
      trace_node_ = trace_node_of(on);
      block(on.body, 1, body);
      probe_piece_.clear();
      if (reached_.probe && reached_.tools) {
        prelude_ = "  molp::row(\"" + kind.name + "\", \"" + id + "\", r);\n" + prelude_;
        body += "  molp::stop();\n";
      }
      // The Flow trace: the event reached this row, and its handler runs.
      if (trace_node_ >= 0) {
        prelude_ = "  if (mol_trace::on) mol_trace::fire(" + std::to_string(trace_node_) + ", " + trace_object() + ", " + cpp_name(on.params[0].name, true) + ");\n" + prelude_;
        traced_nodes_.insert(trace_node_);
      }
      trace_node_ = -1;
      std::string params = table + "& t, size_t r, const " + event + "& " + cpp_name(on.params[0].name, true) + row_params();
      rules_ += "// on " + on.name + ". From " + source_line(on) + ", " + id + ".\ninline void on_" + on.name + "(" + params + ") {\n" + prelude_ + body + "}\n\n";
      std::string keys;
      for (DeclP& m : kind.members) {
        if (m->kind == DK::Key) keys = "w." + world_name() + table + "." + column(cpp_name(m->name, false), m->vtype);
      }
      if (!keys.empty()) keys = keys.substr(0, keys.find("t.")) + keys.substr(keys.find("t.") + 2, keys.find("[r]") - keys.find("t.") - 2);
      std::string call = namespace_of(module_.name) + "::on_" + on.name + "(w." + world_name() + table + ", " + (keys.empty() ? "0" : "r_") + ", e_" + world_args() + ");";
      world_.ons.push_back({on.params[0].resolved->decl, keys, call});
      {
        qualify_ = true;
        std::string event_type = cpp_type(on.params[0].resolved);
        qualify_ = false;
        bool has_id = false;
        for (const Param& p : on.params[0].resolved->decl->params) has_id = has_id || p.name == "id";
        std::string body_text = event_type + " e_{};\n    mol::from_json(j.at(\"value\"), e_);\n    ";
        if (keys.empty()) {
          body_text += call;
          if (on.name == "begin") world_.begin = "{\n    " + event_type + " e_{};\n    mol::set_seed(e_, seed);\n    " + call + "\n  }";
        } else {
          body_text += "decltype(" + keys + ")::value_type to_{};\n    mol::from_json(j.at(\"to\"), to_);\n    ";
          if (has_id) body_text += "e_.id = to_;\n    ";
          body_text += "std::vector<std::pair<decltype(to_), " + event_type + ">> q_{{to_, e_}};\n    mol::deliver(q_, " + keys + ", [&](size_t r_, const auto& e_) { " + call + " });";
        }
        world_.sends.push_back({on.name, body_text});
      }
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(on.span, id, u.reason);
    }
    trace_node_ = -1;
    in_rule_ = false;
  }

  // What a row function takes after its table, and the same as `w` holds it.
  std::string row_params() {
    std::string out;
    for (Decl* face : rule_faces_) out += ", const " + (home_[face] == &module_ ? face->name + "Face" : namespace_of(home_[face]->name) + "::" + face->name + "Face") + "& " + face_param(*face);
    for (Decl* state : rule_states_) out += ", const " + state->name + "s& state_" + state->name;
    if (uses_tick_) out += ", int64_t tick";
    if (uses_box_) out += ", Outbox& out_";
    return out;
  }

  std::string world_args() {
    std::string out;
    for (Decl* face : rule_faces_) out += ", w." + dotless(home_[face]->name) + "_" + face->name + "Face";
    for (Decl* state : rule_states_) out += ", w." + world_name() + state->name + "s";
    if (uses_tick_) out += ", w.tick";
    if (uses_box_) out += ", w." + world_name() + "out";
    return out;
  }

  std::string world_name() { return dotless(module_.name) + "_"; }

  void start_row() {
    in_rule_ = true;
    uses_tick_ = false;
    uses_box_ = false;
    rule_columns_.clear();
    rule_faces_.clear();
    rule_states_.clear();
    prelude_.clear();
    hoisted_.clear();
    written_.clear();
    pending_writes_.clear();
    read_columns_.clear();
    query_face_.clear();
  }

  void finish_row(const std::string& table) {
    auto& columns = tables_[table];
    for (const auto& c : rule_columns_) {
      if (std::find(columns.begin(), columns.end(), c) == columns.end()) columns.push_back(c);
    }
    if (std::find(table_order_.begin(), table_order_.end(), table) == table_order_.end()) table_order_.push_back(table);
  }

  void piece_join(Decl& kind, Decl& join, const std::string& table) {
    std::string id = kind.name + ": " + piece_header(join);
    try {
      start_row();
      Decl* face = join.join_face;
      if (face == nullptr || home_[face] != &module_) throw Unsupported{"the face is in another module"};
      std::string body;
      indent_ = 2;
      for (FieldInit& f : join.fields) {
        std::string name = cpp_name(f.name, false);
        std::string value = f.value ? expr(*f.value, 0) : column(name, field_type(*face, f.name));
        body += pad(2) + "out." + name + ".push_back(" + value + ");\n";
      }
      if (Decl* key = face_key(*face)) body += pad(2) + "out.key.push_back(" + column(cpp_name(key->name, false), key->vtype) + ");\n";
      if (uses_tick_) throw Unsupported{"a join can't read the tick yet"};
      std::string text = "// join " + join.name + ". From " + source_line(join) + ". Taken at the end of a tick, so reads can't depend on rule order.\n";
      text += "inline " + join.name + "Face snapshot(const " + table + "& t) {\n  " + join.name + "Face out;\n";
      text += "  for (size_t r = 0; r < t.count; r += 1) {\n" + prelude_ + body + "  }\n  out.count = t.count;\n  return out;\n}\n\n";
      rules_ += text;
      finish_row(table);
      world_.members.push_back(namespace_of(module_.name) + "::" + face->name + "Face " + world_name() + face->name + "Face;");
      std::vector<std::string> face_fields;
      for (DeclP& f : face->members) face_fields.push_back(cpp_name(f->name, false));
      if (face_key(*face) != nullptr) face_fields.push_back("key");
      face_fields.push_back("count");
      world_.walk.emplace_back(world_name() + face->name + "Face", face_fields);
      world_.faces.push_back("w." + world_name() + face->name + "Face = " + namespace_of(module_.name) + "::snapshot(w." + world_name() + table + ");");
    } catch (const Unsupported& u) {
      skip(join.span, id, u.reason);
    }
    in_rule_ = false;
  }

  const Type* field_type(Decl& face, const std::string& name) {
    for (DeclP& f : face.members) {
      if (f->name == name) return f->vtype;
    }
    throw Unsupported{"no field `" + name + "`"};
  }

  std::string cpp_string(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
      if (c == '"' || c == '\\') out += '\\';
      out += c;
    }
    return out + "\"";
  }

  bool uses_samples(const Expr& e) {
    if (e.kind == EK::Name && e.ref == Ref::Builtin && (e.text == "any" || e.text == "unit")) return true;
    for (const ExprP& kid : e.kids) {
      if (uses_samples(*kid)) return true;
    }
    return false;
  }

  // An always line with no row: run over seeded samples when it says `any`, otherwise once.
  void piece_always(Decl& d) {
    std::string id = "always " + format_expr(*d.value);
    try {
      global_ = false;
      indent_ = 2;
      std::string test = expr(*d.value, 0);
      std::string name = "always_" + std::to_string(checks_.size() + 1);
      std::string text = source_line(d) + " " + id;
      std::string out = "// " + id + ". From " + source_line(d) + ".\n";
      out += "inline void " + name + "(mol::Report& report) {\n  mol::Sample sample{" + std::to_string(d.span.line) + "};\n";
      out += "  for (uint64_t i = 0; i < " + std::string(uses_samples(*d.value) ? "kSamples" : "1") + "; i += 1) {\n";
      out += pad(2) + "report.check(" + test + ", " + cpp_string(text) + ", i);\n  }\n}\n\n";
      checks_.push_back({name, out});
    } catch (const Unsupported& u) {
      skip(d.span, id, u.reason);
    }
  }

  // A literal in a case, of the C++ type that `t` lowers to.
  std::string case_value(const VectorValue& v, const Type* t, const std::string& where) {
    auto bad = [&](const std::string& why) { throw BadVector{where + ": " + why}; };
    if (t->kind == TK::Float) {
      if (v.kind != VectorValue::Text || !hex_bits(v.text)) bad("a real number is its bits, as a \"0x...\" string of 16 digits");
      if (t->rank == 1) bad("f32 vectors aren't supported yet");
      return "mol::bits(" + v.text + "ull)";
    }
    if (t->kind == TK::Int) {
      if (v.kind != VectorValue::Number) bad("an integer is a plain number");
      return cpp_type(t) + "(" + v.text + (t->is_signed ? "" : "u") + ")";
    }
    if (t->kind == TK::Bool) {
      if (v.kind != VectorValue::Bool) bad("expected true or false");
      return v.text;
    }
    if (t->kind == TK::Vec3) {
      if (v.kind != VectorValue::List || v.items.size() != 3) bad("a Vec3 is a list of three");
      return "mol::Vec3{" + case_value(v.items[0], project_.types->f64(), where) + ", " + case_value(v.items[1], project_.types->f64(), where) + ", " + case_value(v.items[2], project_.types->f64(), where) + "}";
    }
    throw Unsupported{"a vector can't hold " + t->name + " yet"};
  }

  void piece_vector(Decl& d) {
    std::string id = "vector " + d.name;
    std::string path = strip_quotes(d.label);
    std::string file = dir_of(project_.files[module_.file].path) + path;
    std::vector<const Param*> params;
    const Type* out_type = nullptr;
    std::string call;
    const Expr& v = *d.value;
    try {
      if (v.kind == EK::Field) {
        Decl* recipe = nullptr;
        for (DeclP& m : module_.decls) {
          if (m->kind == DK::Recipe && m->name == v.kids[0]->text) recipe = m.get();
        }
        if (recipe == nullptr) throw Unsupported{"the recipe is in another module"};
        std::string args;
        for (size_t i = 0; i < recipe->params.size(); i += 1) {
          params.push_back(&recipe->params[i]);
          args += (i > 0 ? ", " : "") + std::string("c.a") + std::to_string(i);
        }
        for (DeclP& m : recipe->members) {
          if (m->kind == DK::Level && m->name == v.text) out_type = m->value->type;
        }
        call = recipe->name + "_recipe{" + args + "}." + cpp_name(v.text, false) + "()";
      } else {
        Decl* fn = nullptr;
        for (DeclP& m : module_.decls) {
          if ((m->kind == DK::Fn || m->kind == DK::Const) && m->name == v.text) fn = m.get();
        }
        if (fn == nullptr) throw Unsupported{"it names something this module doesn't lower"};
        std::string args;
        for (size_t i = 0; i < fn->params.size(); i += 1) {
          params.push_back(&fn->params[i]);
          args += (i > 0 ? ", " : "") + std::string("c.a") + std::to_string(i);
        }
        out_type = fn->vtype;
        call = cpp_name(fn->name, false) + (fn->kind == DK::Fn ? "(" + args + ")" : "");
      }
      VectorFile vectors;
      std::string error;
      if (!read_vector_file(file, vectors, error)) {
        problems_.push_back({vectors.missing ? Code::MOL0603 : Code::MOL0606, d.span, id + ", " + path + ": " + error});
        return;
      }
      if (vectors.cases.empty()) {
        problems_.push_back({Code::MOL0606, d.span, id + ", " + path + ": it has no cases, so it checks nothing"});
        return;
      }
      std::string fields;
      for (size_t i = 0; i < params.size(); i += 1) fields += "    " + cpp_type(params[i]->resolved) + " a" + std::to_string(i) + ";\n";
      fields += "    " + cpp_type(out_type) + " out;\n";
      std::string rows;
      for (size_t c = 0; c < vectors.cases.size(); c += 1) {
        const VectorCase& one = vectors.cases[c];
        std::string where = "case " + std::to_string(c);
        if (one.in.size() != params.size()) throw BadVector{where + ": it has " + std::to_string(one.in.size()) + " inputs, and this takes " + std::to_string(params.size())};
        std::string row = "    {";
        for (size_t i = 0; i < params.size(); i += 1) row += case_value(one.in[i], params[i]->resolved, where) + ", ";
        rows += row + case_value(one.out, out_type, where) + "},\n";
      }
      std::string name = "vector_" + d.name;
      std::string out = "// vector " + d.name + ": " + std::to_string(vectors.cases.size()) + " cases from " + path + ". From " + source_line(d) + ".\n";
      out += "inline void " + name + "(mol::Report& report) {\n  struct Case {\n" + fields + "  };\n  static const Case cases[] = {\n" + rows + "  };\n";
      out += "  for (uint64_t i = 0; i < " + std::to_string(vectors.cases.size()) + "; i += 1) {\n    const Case& c = cases[i];\n";
      out += "    report.check(mol::same(" + call + ", c.out), " + cpp_string(source_line(d) + " vector " + d.name + ", case") + ", i);\n  }\n}\n\n";
      checks_.push_back({name, out});
    } catch (const BadVector& bad) {
      problems_.push_back({Code::MOL0606, d.span, id + ", " + path + ": " + bad.why});
    } catch (const Unsupported& u) {
      skip(d.span, id, u.reason);
    }
  }

  std::string strip_quotes(const std::string& s) { return s.size() >= 2 ? s.substr(1, s.size() - 2) : s; }

  std::string dir_of(const std::string& path) {
    size_t slash = path.rfind('/');
    return slash == std::string::npos ? "" : path.substr(0, slash + 1);
  }

  // `lose gun[1]`: the kind's wear line says which art names the part and how the row's own changes take it.
  std::string lose_text(const Stmt& s) {
    Decl& wear = *s.wear;
    Decl* art = nullptr;
    Decl* var = nullptr;
    for (DeclP& m : cur_kind_->members) {
      if (m->kind == DK::Art && m->name == wear.name) art = m.get();
      if (m->kind == DK::Var && m->name == wear.bind) var = m.get();
    }
    Decl* recipe = art->value->type->decl;
    const Type* id = nullptr;
    for (DeclP& p : recipe->members) {
      if (p->kind == DK::Identity) id = p->vtype;
    }
    cpp_type(id);
    std::string path = cpp_string(s.name);
    if (s.a->kind == EK::Index) path = "std::string(" + path + ") + \"[\" + std::to_string(" + expr(*s.a->kids[1], 0) + ") + \"]\"";
    pending_writes_.insert(cpp_name(var->name, false));
    // A seed may have no wing[3], and then there's nothing to lose.
    return "if (int32_t part = mol::number_of(" + decl_type_name_any(*recipe) + "_recipe::rows(" + column(art->name, id) + "), " + path + "); part >= 0) " + column(cpp_name(var->name, false), var->vtype) + " = " + as(*wear.value, var->vtype, 0) + ";";
  }

  void piece_rule(Decl& kind, Decl& rule, const std::string& table) {
    std::string id = kind.name + "." + rule.name;
    cur_kind_ = &kind;
    try {
      start_row();
      trace_node_ = trace_node_of(rule);
      std::string cond;
      if (rule.every) {
        uses_tick_ = true;
        cond = pad(2) + "if (mol::wrap(tick, int64_t(" + expr(*rule.every, 0) + ")) != 0) continue;\n";
      }
      if (rule.cond) {
        indent_ = 2;
        cond += pad(2) + "if (!(" + test(*rule.cond, 0) + ")) continue;\n";
      }
      std::string body;
      probe_piece_ = "rule " + id;
      saw_known_ = false;
      block(rule.body, 2, body);
      probe_piece_.clear();
      if (saw_known_) prelude_ = "    mol::known_table = \"" + kind.name + "\"; mol::known_row = r;\n" + prelude_;
      if (reached_.probe && reached_.tools) prelude_ = "    molp::row(\"" + kind.name + "\", \"" + id + "\", r);\n" + prelude_;
      // The Flow trace: each row is checked, and runs once its condition holds.
      if (trace_node_ >= 0) {
        prelude_ = "    if (mol_trace::on) mol_trace::row(" + std::to_string(trace_node_) + ", " + trace_object() + ");\n" + prelude_;
        cond += "    if (mol_trace::on) mol_trace::ran();\n";
        traced_nodes_.insert(trace_node_);
      }
      std::string params = table + "& t" + row_params();
      (rule.paused ? world_.paused : world_.rules).push_back(namespace_of(module_.name) + "::" + rule.name + "(w." + world_name() + table + world_args() + ");");
      std::string text = "// rule " + rule.name + ". From " + source_line(rule) + ", " + id + ".\n";
      text += "inline void " + rule.name + "(" + params + ") {\n";
      text += "  for (size_t r = 0; r < t.count; r += 1) {\n" + prelude_ + cond + body + "  }\n" + (reached_.probe && reached_.tools ? "  molp::stop();\n" : "") + "}\n\n";
      rules_ += text;
      world_.costs.emplace_back(id, text.size());
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(rule.span, id, u.reason);
    }
    trace_node_ = -1;
    in_rule_ = false;
  }

  std::string struct_text(Decl& d) {
    std::string guard = "MOLTEN_TYPE_" + dotless(home_[&d]->name) + "_" + d.name;
    std::string out = "#ifndef " + guard + "\n#define " + guard + "\n";
    if (d.kind == DK::TypeStruct && d.members.empty()) {
      out += "// stub type " + d.name + ": the engine's own value, carried here as a handle.\nstruct " + d.name + " {\n  uint64_t handle = 0;\n  auto operator<=>(const " + d.name + "&) const = default;\n};\n";
    } else if (d.kind == DK::TypeEnum) {
      out += "enum class " + d.name + " {";
      for (size_t i = 0; i < d.names.size(); i += 1) out += (i > 0 ? ", " : " ") + cpp_name(d.names[i], false);
      out += " };\n";
    } else {
      out += "struct " + d.name + " {\n";
      for (DeclP& f : d.members) out += "  " + cpp_type(f->vtype) + " " + cpp_name(f->name, false) + "{};\n";
      if (d.kind == DK::Event) {
        for (Param& p : d.params) out += "  " + cpp_type(p.resolved) + " " + cpp_name(p.name, false) + "{};\n";
      }
      out += "};\n";
    }
    if (reached_.tools) out += walker(d);
    return out + "#endif\n";
  }

  // How the tools walk a value of this type: to JSON, to a digest and back from an input.
  std::string walker(Decl& d) {
    if (d.kind == DK::TypeEnum) {
      std::string names;
      for (const std::string& n : d.names) names += (names.empty() ? "\"" : ", \"") + n + "\"";
      return "inline std::vector<std::string> mol_names(" + d.name + "*) { return {" + names + "}; }\n";
    }
    std::string out = "template <class V> void mol_fields(" + d.name + "& s, V& v) {\n  (void)s;\n  (void)v;\n";
    if (d.kind == DK::TypeStruct && d.members.empty()) out += "  v.handle(s.handle);\n";
    for (DeclP& f : d.members) out += "  v.field(" + cpp_string(f->name) + ", s." + cpp_name(f->name, false) + ");\n";
    if (d.kind == DK::Event) {
      for (Param& p : d.params) out += "  v.field(" + cpp_string(p.name) + ", s." + cpp_name(p.name, false) + ");\n";
    }
    return out + "}\n";
  }

  // Stubs sit in their own namespace, so every type they name is written in full.
  std::string stub_text(Decl& d) {
    qualify_ = true;
    std::string text = stub_line(d);
    qualify_ = false;
    return text;
  }

  std::string stub_line(Decl& d) {
    if (d.kind == DK::Const) {
      return "// stub " + d.name + ": the engine must provide this.\nextern " + cpp_type(d.vtype) + " " + stub_short(d) + ";\n";
    }
    int any = 0;
    for (const Param& p : d.params) any += p.resolved->kind == TK::Any ? 1 : 0;
    std::string prefix;
    if (any > 0) {
      prefix = "template <";
      for (int i = 0; i < any; i += 1) prefix += (i > 0 ? ", class T" : "class T") + std::to_string(i);
      prefix += ">\n";
    }
    return "// stub " + d.name + ": the engine must provide this. It's declared in stubs.mol and has no body here.\n" + prefix + cpp_type(d.vtype) + " " + stub_short(d) + "(" + param_list(d, true) + ");\n";
  }

  std::string in_namespace(const std::string& space, const std::string& text) { return "namespace " + space + " {\n\n" + text + "\n}  // namespace " + space + "\n\n"; }

  std::string header(const std::string& source) {
    std::string out = "// Generated by molten from " + source + ". Change the source, not this file.\n";
    out += "// Build with -ffp-contract=off. molten.hpp says why.\n#pragma once\n#include \"molten.hpp\"\n";
    if (reached_.probe) out += "#include \"molten_probe.hpp\"\n";
    if (reached_.flow != nullptr) out += "#include \"molten_trace.hpp\"\n";
    if (reached_.tune != nullptr) out += "#include \"molten_tune.hpp\"\n";
    if (reached_.views != nullptr) out += "#include \"molten_view.hpp\"\n";
    if (!world_.ui_draws.empty()) out += "#include \"molten_ui.hpp\"\n";
    for (Module* m : uses_) out += "#include \"" + m->short_name + ".hpp\"\n";
    out += "\n";
    if (uses_live_) out += kLiveCpp;

    // Types live in the module that declared them, each after the types it holds. Stubs follow, and they can read any type.
    std::string space;
    std::string run;
    auto flush = [&]() {
      if (!run.empty()) out += in_namespace(space, run);
      run.clear();
    };
    for (Decl* d : needed_types_) {
      std::string home = namespace_of(home_[d]->name);
      if (home != space) flush();
      space = home;
      run += struct_text(*d);
    }
    flush();
    for (Decl* face : row_faces_) out += "namespace " + namespace_of(home_[face]->name) + " {\nstruct " + face->name + "Face;\n}\n\n";
    std::vector<std::string> spaces;
    std::map<std::string, std::string> by_space;
    for (Decl* d : needed_stubs_) {
      std::string home = stub_space(*d);
      if (by_space.count(home) == 0) spaces.push_back(home);
      by_space[home] += stub_text(*d);
    }
    for (const std::string& name : spaces) out += in_namespace(name, by_space[name]);

    std::string ns = namespace_of(module_.name);
    out += "namespace " + ns + " {\n\n";
    for (const std::string& table : table_order_) {
      out += "// One table, one column per field a lowered rule touches. Only those columns exist yet.\n";
      out += "struct " + table + " {\n";
      for (const auto& c : tables_[table]) out += "  std::vector<" + c.second + "> " + c.first + ";\n";
      out += "  size_t count = 0;\n};\n\n";
    }
    out += faces_ + news_;
    if (!box_.empty()) {
      out += "// What this tick's rules leave for the tick to act on.\nstruct Outbox {\n";
      for (const auto& line : box_) out += "  " + line.first + " " + line.second + ";\n";
      out += "};\n\n";
    }
    if (!prototypes_.empty()) out += prototypes_ + "\n";
    std::string retune;
    for (Decl* d : const_order()) {
      out += consts_[d] + "\n";
      if (tune_values_.count(d) != 0) retune += "  " + cpp_name(d->name, false) + " = " + tune_values_[d] + ";\n";
    }
    if (!retune.empty()) out += "// This module's tunables, from the kept values, and each const that reads one, for a fresh start.\ninline void tune_apply_() {\n" + retune + "}\n\n";
    out += fns_ + recipes_ + rules_ + spawns_;
    out += entries_text_ + rules_note_ + cuts_note_;
    out += "}  // namespace " + ns + "\n";
    return out;
  }

  // Vectors and always lines. MOLTEN_NO_MAIN leaves the entry point out, for the WASM exports.
  std::string check_file(const std::string& source) {
    std::string ns = namespace_of(module_.name);
    std::string out = "// Generated by molten from " + source + ": its vectors and always lines. Change the source, not this file.\n";
    out += "#include \"" + module_.short_name + ".hpp\"\n\nnamespace " + ns + " {\n\n";
    out += "#ifndef MOLTEN_SAMPLES\n#define MOLTEN_SAMPLES 4096\n#endif\ninline constexpr uint64_t kSamples = MOLTEN_SAMPLES;\n\n";
    for (const auto& c : checks_) out += c.second;
    out += "inline void check_all(mol::Report& report) {\n";
    for (const auto& c : checks_) out += "  " + c.first + "(report);\n";
    out += "}\n\n}  // namespace " + ns + "\n\n";
    out += "#ifndef MOLTEN_NO_MAIN\n#include <cstdio>\n\nint main() {\n  static mol::Report report;\n  " + ns + "::check_all(report);\n";
    out += "  std::fputs(report.text, stdout);\n  std::printf(\"%d checks, %d failed\\n\", report.checks, report.failures);\n  return report.failures == 0 ? 0 : 1;\n}\n#endif\n";
    return out;
  }

  // Each const after everything it reads, including through fns, so startup order is right.
  std::vector<Decl*> const_order() {
    std::vector<Decl*> out;
    std::set<Decl*> seen;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Const && consts_.count(d.get()) != 0) visit_const(d.get(), seen, out);
    }
    return out;
  }

  void visit_const(Decl* d, std::set<Decl*>& seen, std::vector<Decl*>& out) {
    if (!seen.insert(d).second) return;
    for (Decl* read : d->reads) visit_const(read, seen, out);
    if (d->kind == DK::Const && consts_.count(d) != 0) out.push_back(d);
  }

  const Project& project_;
  Module& module_;
  std::string source_;
  std::string probe_piece_;
  int trace_node_ = -1;  // A play build's: the graph node whose code this is, for the Flow trace; -1 for none.
  bool lvalue_ = false;  // Lowering what an assignment writes: not a read.
  std::set<int> traced_nodes_, traced_edges_;
  bool in_fn_ = false;
  std::vector<ProbeNumber> numbers_;
  std::map<const Decl*, Module*> home_;
  std::vector<NotLowered> skipped_;
  std::vector<Decl*> needed_types_;
  std::vector<Decl*> needed_stubs_;
  struct ByName {
    bool operator()(const Module* a, const Module* b) const { return a->name < b->name; }
  };
  std::set<Module*, ByName> uses_;  // By name, so the output doesn't follow where things sit in memory.
  std::map<Decl*, std::string> consts_;
  std::map<Decl*, std::string> tune_values_;  // A play build: what a fresh start sets each retuned const to.
  std::string prototypes_, fns_, rules_, recipes_, faces_, prelude_;
  std::vector<std::pair<std::string, std::string>> checks_;
  std::vector<LowerProblem> problems_;
  std::map<const Decl*, std::set<std::string>> hoisted_;
  std::set<std::string> written_, pending_writes_, read_columns_;
  std::vector<Decl*> rule_faces_;
  std::vector<Decl*> rule_states_;
  std::map<const Expr*, std::string> query_face_;
  std::string row_face_;
  bool in_recipe_ = false;
  bool in_part_ = false;
  Decl* cur_kind_ = nullptr;
  int entries_ = 0;
  bool uses_part_health_ = false;
  std::string entries_text_;
  std::vector<Decl*> row_faces_;
  std::vector<std::pair<std::string, std::string>> box_;
  std::map<std::string, std::string> art_fields_;
  std::set<std::string> spawned_;
  std::string news_, spawns_, cuts_note_;
  WorldParts world_;
  bool uses_box_ = false;
  std::string rules_note_;
  const Reached& reached_;
  bool qualify_ = false;
  std::map<std::string, std::vector<std::pair<std::string, std::string>>> tables_;
  std::vector<std::string> table_order_;
  std::vector<std::pair<std::string, std::string>> rule_columns_;
  const Type* current_ret_ = nullptr;
  bool in_rule_ = false;
  bool uses_tick_ = false;
  bool uses_live_ = false;  // A rule reads `now` or `entropy()`: the game isn't deterministic, and the header says so.
  bool global_ = false;
  int indent_ = 1;
  int fold_depth_ = 0;
};

}  // namespace

std::string view_cpp_member(const std::string& name) { return cpp_name(name, false); }

namespace {

std::string jq(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

}  // namespace

// What a recipe holds, for any seed: its arguments and its parts. Sizes and digests of generated parts
// depend on the seed, so `molten parts` gives those. Room is left for what a listing will need later.
std::string recipe_manifest(const Project& project, const Module& module, Decl& recipe, std::vector<LowerProblem>& problems) {
  std::string out = "{\n  \"schema\": \"molten-recipe@1\",\n  \"id\": " + jq(module.name + "/" + recipe.name) + ",\n  \"args\": [";
  bool first = true;
  for (const Param& p : recipe.params) {
    std::string type = p.resolved != nullptr ? p.resolved->name : "";
    std::string range = "null";
    if (p.low) range = "[" + jq(format_expr(*p.low)) + ", " + jq(format_expr(*p.high)) + "]";
    if (p.resolved != nullptr && p.resolved->kind == TK::Enum) {
      range = "[";
      for (size_t i = 0; i < p.resolved->decl->names.size(); i += 1) range += (i > 0 ? ", " : "") + jq(p.resolved->decl->names[i]);
      range += "]";
    }
    out += std::string(first ? "\n" : ",\n") + "    {\"name\": " + jq(p.name) + ", \"type\": " + jq(type) + ", \"range\": " + range + ", \"default\": " + (p.fallback ? jq(format_expr(*p.fallback)) : "null") + "}";
    first = false;
  }
  out += "\n  ],\n  \"tags\": [],\n  \"author\": null,\n  \"licence\": null,\n  \"origin\": null,\n  \"previews\": [],\n  \"levels\": [";
  std::string levels;
  for (const DeclP& m : recipe.members) {
    if (m->kind == DK::Level) levels += (levels.empty() ? "" : ", ") + jq(m->name);
  }
  out += levels + "],\n  \"parts\": [";
  first = true;
  for (const DeclP& m : recipe.members) {
    if (m->kind != DK::Part) continue;
    std::string tags;
    for (const std::string& tag : m->names) tags += (tags.empty() ? "" : ", ") + jq(tag);
    std::string values;
    for (const FieldInit& f : m->fields) {
      if (f.value && f.name != "number") values += (values.empty() ? "" : ", ") + jq(f.name) + ": " + jq(format_expr(*f.value));
    }
    FileFacts file;
    if (!m->value) file = file_facts(project, module, *m, problems);
    out += std::string(first ? "\n" : ",\n") + "    {\"path\": " + jq(m->name) + ", \"each\": " + (m->key ? jq(format_expr(*m->key)) : "null") + ", \"kind\": " + (m->value ? "\"generated\"" : "\"file\"") + ", \"tags\": [" + tags + "], \"values\": {" + values + "}, \"parent\": " + (m->target ? jq(format_expr(*m->target)) : "null") + ", \"levels\": [" + levels + "], \"size\": " + (m->value ? "null" : std::to_string(file.size)) + ", \"digest\": " + (m->value ? "null" : jq(hex64(file.digest))) + "}";
    first = false;
  }
  return out + "\n  ]\n}\n";
}

std::string world_header(const std::vector<Module*>& order, std::map<Module*, LoweredCpp>& lowered, bool trace) {
  bool any = false;
  for (Module* m : order) any = any || !lowered[m].world.rules.empty() || !lowered[m].world.ons.empty();
  if (!any) return "";
  std::string out = "// Generated by molten: every table, face and queue of this build, and one tick over them. Change the source, not this file.\n#pragma once\n";
  for (Module* m : order) {
    if (lowered[m].world.ui) {
      out += "#include \"molten_ui.hpp\"\n";
      break;
    }
  }
  if (trace) out += "#include \"molten_trace.hpp\"\n";
  for (Module* m : order) {
    if (m->name != "stubs") out += "#include \"" + m->short_name + ".hpp\"\n";
  }
  out += "\nnamespace molten_world {\n\nstruct World {\n  int64_t tick = 0;\n";
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.members) out += "  " + line + "\n";
  }
  out += "};\n\n// A new world: each state starts, and tables start empty.\ninline void start(World& w) {\n  (void)w;\n";
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.start) out += "  " + line + "\n";
  }
  out += "}\n\n// One tick: last tick's sends land, every rule runs, ends and spawns apply, and each face is taken.\ninline void step(World& w) {\n";
  // A play build's Flow trace: what this step ran is one sample, named by the tick it makes.
  if (trace) out += "  mol_trace::Step trace_step_(w.tick);\n";
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.pauses) {
      std::string run;
      for (Module* other : order) {
        for (const std::string& paused : lowered[other].world.paused) run += "    " + paused + "\n";
      }
      out += run.empty() ? "  if (" + line + ") return;\n" : "  if (" + line + ") {\n" + run + "    return;\n  }\n";
    }
  }
  for (Module* m : order) {
    if (!lowered[m].world.box.empty()) out += "  std::swap(w." + lowered[m].world.box_name + "in, w." + lowered[m].world.box_name + "out);\n";
  }
  for (Module* m : order) {
    for (const WorldQueue& q : lowered[m].world.queues) {
      std::string queue = "w." + lowered[m].world.box_name + "in." + q.name;
      for (Module* other : order) {
        for (const WorldOn& on : lowered[other].world.ons) {
          if (on.event != q.event) continue;
          if (on.keys.empty()) out += "  for (const auto& sent_ : " + queue + ") {\n    const auto& e_ = sent_.second;\n    " + on.call + "\n  }\n";
          else out += "  mol::deliver(" + queue + ", " + on.keys + ", [&](size_t r_, const auto& e_) { " + on.call + " });\n";
        }
      }
      out += "  " + queue + ".clear();\n";
    }
  }
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.rules) out += "  " + line + "\n";
  }
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.apply) out += "  " + line + "\n";
  }
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.faces) out += "  " + line + "\n";
  }
  bool shapes = false, turns = false;
  int shape_line = -1;
  for (Module* m : order) {
    if (lowered[m].world.level && lowered[m].world.level_shapes) shapes = true, shape_line = lowered[m].world.shape_line, turns = lowered[m].world.level_xform;
  }
  std::string hand;
  // A play build asks the views gate for each, as every other drawn line does: its row is its place in the level's shapes.
  if (shapes && shape_line < 0) hand = "    for (const LevelShape& s : level_shapes()) level_draw_shape(s.key, s.at, s.node);\n";
  if (shapes && shape_line >= 0) hand = "    for (size_t i = 0; i < level_shapes().size(); i += 1) {\n      if (mol_view::on(" + std::to_string(shape_line) + ", i)) level_draw_shape(level_shapes()[i].key, level_shapes()[i].at, level_shapes()[i].node);\n    }\n";
  // With transforms, an app that turns its shapes takes each with its turn (EU1).
  std::string turned;
  if (turns) {
    const std::string on = shape_line >= 0 ? "mol_view::on(" + std::to_string(shape_line) + ", i)" : "true";
    turned = "  if (level_draw_shape_turned != nullptr) {\n    for (size_t i = 0; i < level_shapes().size(); i += 1) {\n      if (" + on + ") level_draw_shape_turned(level_shapes()[i].key, level_shapes()[i].at, i < level_shape_turns().size() ? level_shape_turns()[i] : LevelTurn{}, level_shapes()[i].node);\n    }\n    return;\n  }\n";
  }
  if (shapes) hand = "// Hands each shape to the app: draw does, every frame. An app that draws nothing else of the game's can call it alone.\ninline void draw_shapes() {\n" + turned + "  if (level_draw_shape != nullptr) {\n" + hand + "  }\n}\n\n";
  bool gens = false;
  int gen_line = -1;
  for (Module* m : order) {
    if (lowered[m].world.level && lowered[m].world.level_gens) gens = true, gen_line = lowered[m].world.gen_line;
  }
  // Each generator, with the gate its pieces ask: a play build's views line, its row the generator's place in the list.
  std::string gen_hand;
  if (gens) {
    const std::string on = gen_line >= 0 ? "[](size_t row) { return mol_view::on(" + std::to_string(gen_line) + ", row); }" : "[](size_t) { return true; }";
    gen_hand = "// Hands each of the level's catalog generators to the app: draw does, every frame. An app that draws nothing else of the\n"
               "// game's can call it alone.\ninline void draw_gens() {\n  if (level_draw_gen != nullptr) {\n"
               "    for (size_t i = 0; i < level_gens().size(); i += 1) level_draw_gen(level_gens()[i], i, " + on + ");\n  }\n}\n\n";
  }
  out += "  w.tick += 1;\n}\n\n" + std::string(shapes ? kWorldShapesCpp : "") + std::string(turns ? kWorldTurnsCpp : "") + hand + std::string(gens ? kWorldGensCpp : "") + gen_hand + "// What this frame draws and shows.\ninline void draw(const World& w) {\n  (void)w;\n";
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.draws) out += "  " + line + "\n";
  }
  if (shapes) out += "  draw_shapes();\n";
  if (gens) out += "  draw_gens();\n";
  out += "}\n\n";
  // The UI layer (M17): its own pass, after the world's. The host lays the layer out and paints it; the game never reads it.
  bool ui = false;
  std::string theme, kit;
  for (Module* m : order) ui = ui || lowered[m].world.ui, theme += lowered[m].world.ui_theme, kit += lowered[m].world.ui_kit;
  if (ui) {
    out += "// The game's theme: the layer's defaults, with what its `theme` says.\ninline mol_ui::Theme ui_theme() {\n  mol_ui::Theme t;\n" + theme + "  return t;\n}\n\n";
    out += "// The UI layer's pass: each screen builds its ScreenDoc into `ui`. Focus, scroll and what's shut stay in `ui`.\ninline void draw_ui(const World& w, mol_ui::Layer& ui) {\n  (void)w;\n  ui.theme = ui_theme();\n" + (kit.empty() ? "" : "  " + kit + "\n") + "  ui.begin();\n";
    for (Module* m : order) {
      for (const std::string& line : lowered[m].world.ui_draws) out += "  " + line + "\n";
    }
    out += "  ui.end();\n}\n\n";
  }
  return out + "}  // namespace molten_world\n";
}

std::string game_header(const std::vector<Module*>& order, std::map<Module*, LoweredCpp>& lowered, bool play) {
  std::string out = "// Generated by molten: game_snapshot and game_step for this build. Change the source, not this file.\n#pragma once\n#include \"molten_world.hpp\"\n#include \"molten_run.hpp\"\n\n";
  std::set<std::string> defined;
  std::vector<WorldInput> inputs;
  for (Module* m : order) {
    for (const WorldInput& i : lowered[m].world.inputs) {
      if (defined.insert(i.name).second) inputs.push_back(i);
    }
  }
  for (const WorldInput& i : inputs) out += "namespace " + i.space + " {\n" + i.type + " " + i.field + "{};\n}\n";
  out += "\nnamespace molten_game {\n\nusing molten_world::World;\n\n// Every table, by its real name, in one fixed order.\ntemplate <class V> inline void tables(World& w, V& v) {\n";
  for (Module* m : order) {
    for (const WorldTable& t : lowered[m].world.tables) {
      out += "  {\n    auto& t = w." + t.member + ";\n    v.table(" + jq(t.name) + ", " + jq(t.module) + ", t.count);\n";
      for (const std::string& c : t.columns) {
        std::string shown = c;
        if (!shown.empty() && shown.back() == '_') shown.pop_back();
        out += "    v.column(" + jq(shown) + ", t." + c + ");\n";
      }
      out += "  }\n";
    }
  }
  out += "}\n\n// What `save` keeps: state, not the running world. Rows start again from the game's own begin.\ntemplate <class V> inline void saved(World& w, V& v) {\n  (void)w;\n  (void)v;\n";
  for (Module* m : order) {
    for (const WorldSave& s : lowered[m].world.saves) out += "  v.var(" + jq(s.store) + ", " + jq(s.name) + ", " + s.column + ");\n";
  }
  out += "}\n\ntemplate <class V> inline void lets(World& w, V& v) {\n  (void)w;\n  (void)v;\n";
  for (Module* m : order) {
    for (const WorldTable& t : lowered[m].world.tables) {
      if (!t.lets.empty()) out += "  v.lets_of(" + jq(t.name) + ");\n  " + t.lets + "\n";
    }
  }
  out += "}\n\n// What a tick does after its rules, for inputs that land between ticks.\ninline void settle(World& w) {\n  (void)w;\n";
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.apply) out += "  " + line + "\n";
    for (const std::string& line : lowered[m].world.faces) out += "  " + line + "\n";
  }
  out += "}\n\ninline void check_always(World& w, mol::Report& report_) {\n  (void)w;\n  (void)report_;\n";
  for (Module* m : order) {
    for (const std::string& line : lowered[m].world.always) out += "  " + line + "\n";
  }
  // A game with a level: its placed things spawn first, then `event begin` runs.
  std::string level_text, level_path, behaviours;
  std::vector<std::string> level_kinds;
  std::vector<BuiltRegion> level_regions;
  std::vector<std::string> level_takes;
  bool level = false, level_shapes = false, level_gens = false, level_xform = false;
  for (Module* m : order) {
    if (lowered[m].world.level) level = true, behaviours = lowered[m].world.behaviour_schema, level_text = lowered[m].world.level_text, level_path = lowered[m].world.level_path, level_regions = lowered[m].world.level_regions, level_shapes = lowered[m].world.level_shapes, level_gens = lowered[m].world.level_gens, level_xform = lowered[m].world.level_xform;
    level_kinds.insert(level_kinds.end(), lowered[m].world.level_kinds.begin(), lowered[m].world.level_kinds.end());
    level_takes.insert(level_takes.end(), lowered[m].world.level_takes.begin(), lowered[m].world.level_takes.end());
  }
  out += "}\n\n";
  if (level) out += level_runtime_cpp(level_text, level_kinds, level_regions, level_path, level_shapes, level_gens, level_xform, level_takes, behaviours);
  // A play build keeps the level text the world last started from: the editor's `objects` says which values it set, and a
  // `level FILE` taken waits for the next fresh start. Only a play build of a game with a level has it.
  if (level && play) out += "// The level the world last started from, for the editor's `objects` (molten_view_link.hpp). A play build's.\ninline std::string& level_started() {\n  static std::string text;\n  return text;\n}\n\n";
  out += std::string("// The run's seed, to whatever handles `event begin`.\ninline void begin(World& w, uint32_t seed) {\n  (void)w;\n  (void)seed;\n") + (level && play ? "  level_started() = level_text();\n" : "") + (level ? "  level_start(&w, level_text());\n" : "");
  for (Module* m : order) {
    if (!lowered[m].world.begin.empty()) out += "  " + lowered[m].world.begin + "\n";
  }
  out += "}\n\ninline bool set_input(const std::string& name, const mol::Json& j) {\n  (void)j;\n";
  for (const WorldInput& i : inputs) out += "  if (name == " + jq(i.name) + ") {\n    mol::from_json(j, " + i.space + "::" + i.field + ");\n    return true;\n  }\n";
  out += "  return false;\n}\n\n";
  auto entries = [&](const char* fn, std::vector<WorldEntry> WorldParts::*list) {
    out += std::string("inline bool ") + fn + "(World& w, const std::string& name, const mol::Json& j) {\n  (void)w;\n  (void)j;\n";
    for (Module* m : order) {
      for (const WorldEntry& e : lowered[m].world.*list) out += "  if (name == " + jq(e.name) + ") {\n    " + e.body + "\n    return true;\n  }\n";
    }
    out += "  return false;\n}\n\n";
  };
  entries("do_send", &WorldParts::sends);
  entries("do_spawn", &WorldParts::spawns);
  if (std::any_of(order.begin(), order.end(), [&](Module* m) { return !lowered[m].world.attachments.empty(); })) entries("do_attach", &WorldParts::attachments);
  entries("do_action", &WorldParts::actions);
  out += "}  // namespace molten_game\n";
  return out;
}

LoweredCpp lower_cpp(const Project& project, Module& module, const Reached& reached) { return Lowering(project, module, reached).run(); }

}  // namespace molten
