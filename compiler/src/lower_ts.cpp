// Lowers a checked build to the TS engine. The output is one file: every table, rule and recipe the entry reaches.
// lower_cpp.cpp is the model. A piece here says what its C++ twin says, with three differences a reader should keep in mind:
// integers wrap by their type at every step, 64-bit integers are BigInt, and a value is never changed in place, so a
// write to part of a struct or list makes a new one and everything else can share.
#include "project_file.hpp"
#include "lower_ts.hpp"
#include "level.hpp"
#include "import.hpp"
#include "states.hpp"
#include "tunables.hpp"
#include "ui_layer.hpp"

#include <regex>

#include "runtime_dmath.hpp"
#include "cameras.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>

#include "check.hpp"
#include "format.hpp"
#include "targets.hpp"
#include "types.hpp"
#include "vector_file.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

// A build with the level's transforms (EU1) hands each shape its turn too: shape_view.js turns and scales what it draws and
// boxes, as LevelShapes does on the desktop. Only such a build's page changes.
bool turned_shapes(const std::string& code) { return code.find("host.draw_shape?.(s.key, s.at, s.node, s.turn)") != std::string::npos; }

std::string turned_host(std::string host) {
  const std::string from = "host.draw_shape = (key, at, node) => shapes.add(key, at, node)";
  if (size_t at = host.find(from); at != std::string::npos) host.replace(at, from.size(), "host.draw_shape = (key, at, node, turn) => shapes.add(key, at, node, turn)");
  return host;
}

std::string shape_view_turned() {
  std::string v = kTsShapeView;
  auto swap = [&](const std::string& from, const std::string& to) {
    for (size_t at = v.find(from); at != std::string::npos; at = v.find(from, at + to.size())) v.replace(at, from.size(), to);
  };
  swap("  // One shape this frame: its level key, where it stands ({x, y, z}), and its packages/shapes node.\n  add(key, at, node) {",
       "  // One shape this frame: its level key, where it stands ({x, y, z}), its packages/shapes node, and its turn ({yaw, pitch,\n  // roll} in degrees, {sx, sy, sz} along x, up and the map's y), or none.\n  add(key, at, node, turn) {");
  swap("    this.frame.push({ key: String(key), at: [at.x, at.y, at.z], m })", "    this.frame.push({ key: String(key), at: [at.x, at.y, at.z], m, mx: turn ? turn_of(turn) : null })");
  swap("for (const { at, m } of this.frame) {", "for (const { at, m, mx } of this.frame) {");
  swap("        const d = [p[i] + at[0] - cam.eye[0], p[i + 1] + at[1] - cam.eye[1], p[i + 2] + at[2] - cam.eye[2]]",
       "        const q = turned(mx, p[i], p[i + 1], p[i + 2])\n        const d = [q[0] + at[0] - cam.eye[0], q[1] + at[1] - cam.eye[1], q[2] + at[2] - cam.eye[2]]");
  swap("        const nn = norm([n[a * 3] + n[b * 3] + n[c * 3], n[a * 3 + 1] + n[b * 3 + 1] + n[c * 3 + 1], n[a * 3 + 2] + n[b * 3 + 2] + n[c * 3 + 2]])",
       "        const nn = norm(normal_of(mx, [n[a * 3] + n[b * 3] + n[c * 3], n[a * 3 + 1] + n[b * 3 + 1] + n[c * 3 + 1], n[a * 3 + 2] + n[b * 3 + 2] + n[c * 3 + 2]]))");
  swap("        for (let k = 0; k < 3; k += 1) lo[k] = Math.min(lo[k], p[i + k] + at[k]), hi[k] = Math.max(hi[k], p[i + k] + at[k])",
       "        const q = turned(mx, p[i], p[i + 1], p[i + 2])\n        for (let k = 0; k < 3; k += 1) lo[k] = Math.min(lo[k], q[k] + at[k]), hi[k] = Math.max(hi[k], q[k] + at[k])");
  v += "// A level transform as a 3x3 matrix, rows first (x, up, and the map's y on z): Ryaw Rpitch Rroll, then the scale. Yaw turns\n"
       "// +x onto +z, pitch raises +x toward up, roll turns up toward +z, as compiler/src/level_xform.hpp and LevelShapes::turn_of.\n"
       "function turn_of(t) {\n  const r = Math.PI / 180, a = t.yaw * r, b = t.pitch * r, g = t.roll * r\n"
       "  const ry = [Math.cos(a), 0, -Math.sin(a), 0, 1, 0, Math.sin(a), 0, Math.cos(a)]\n"
       "  const rp = [Math.cos(b), -Math.sin(b), 0, Math.sin(b), Math.cos(b), 0, 0, 0, 1]\n"
       "  const rr = [1, 0, 0, 0, Math.cos(g), -Math.sin(g), 0, Math.sin(g), Math.cos(g)]\n"
       "  const mul = (l, m) => [0, 1, 2, 3, 4, 5, 6, 7, 8].map((k) => l[Math.floor(k / 3) * 3] * m[k % 3] + l[Math.floor(k / 3) * 3 + 1] * m[3 + k % 3] + l[Math.floor(k / 3) * 3 + 2] * m[6 + k % 3])\n"
       "  const m = mul(mul(ry, rp), rr), s = [t.sx, t.sy, t.sz]\n  return { m: m.map((v, k) => v * s[k % 3]), r: m, s }\n}\n"
       "const turned = (mx, x, y, z) => (mx === null ? [x, y, z] : [mx.m[0] * x + mx.m[1] * y + mx.m[2] * z, mx.m[3] * x + mx.m[4] * y + mx.m[5] * z, mx.m[6] * x + mx.m[7] * y + mx.m[8] * z])\n"
       "// A normal under the turn: turned, and unscaled (the inverse transpose of a turn times a scale).\n"
       "const normal_of = (mx, n) => (mx === null ? n : [0, 1, 2].map((i) => mx.r[i * 3] * n[0] / mx.s[0] + mx.r[i * 3 + 1] * n[1] / mx.s[1] + mx.r[i * 3 + 2] * n[2] / mx.s[2]))\n";
  return v;
}

}  // namespace

bool run_on_ts = false;

namespace {

enum Prec { kTernary = 3, kOr = 4, kAnd = 5, kEq = 9, kCompare = 10, kAdd = 12, kMul = 13, kUnary = 15, kPrimary = 16 };

struct Unsupported {
  std::string reason;
};

struct BadVector {
  std::string why;
};

std::string js_name(const std::string& name, bool in_rule) {
  static const std::set<std::string> taken = {
      "arguments", "await", "break", "case", "catch", "class", "const", "continue", "debugger", "default", "delete", "do", "else", "enum", "eval", "export", "extends", "false", "finally", "for",
      "function", "if", "implements", "import", "in", "instanceof", "interface", "let", "new", "null", "of", "package", "private", "protected", "public", "return", "static", "super", "switch",
      "this", "throw", "true", "try", "typeof", "var", "void", "while", "with", "yield", "M", "Math", "Number", "BigInt", "String", "host"};
  if (taken.count(name) != 0 || (in_rule && (name == "t" || name == "r"))) return name + "_";
  return name;
}

std::string prefix_of(const std::string& module) {
  std::string out = module;
  std::replace(out.begin(), out.end(), '.', '_');
  return out + "$";
}

std::string wrap_if(bool needed, const std::string& text) { return needed ? "(" + text + ")" : text; }

std::string js_string(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    if (c == '\n') {
      out += "\\n";
      continue;
    }
    out += c;
  }
  return out + "\"";
}

std::string dotless(std::string s) {
  std::replace(s.begin(), s.end(), '.', '_');
  return s;
}

bool wide(const Type* t) { return t->kind == TK::Int && t->bits == 64; }

// An integer of this type from a JS number that holds it exactly, or a BigInt for 64 bits.
std::string wrapped(const Type* t, const std::string& text) {
  if (t->bits == 64) return std::string(t->is_signed ? "M.i(" : "M.u(") + text + ")";
  if (t->bits == 32) return "(" + text + (t->is_signed ? " | 0)" : " >>> 0)");
  if (t->is_signed) return "(" + text + " << " + std::to_string(32 - t->bits) + " >> " + std::to_string(32 - t->bits) + ")";
  return "(" + text + " & " + std::to_string((1L << t->bits) - 1) + ")";
}

// What the build shares across its modules: one file, so one list of types, stubs and consts.
struct Whole {
  const Project& project;
  bool typed;
  std::map<const Decl*, Module*> home;
  std::vector<Decl*> types;
  std::set<Decl*> seen_types;
  std::map<Decl*, std::string> consts;
  std::vector<Decl*> stubs;
  std::string aliases, descriptors;
  std::string save_store;  // A build has one store, as in C++.
  bool live = false;       // A rule reads `now` or `entropy()`: the game isn't deterministic.
  std::map<Decl*, std::string> tune_values;  // A play build: what a fresh start sets each retuned const to.
};

struct On {
  Decl* event = nullptr;
  std::string keys, call;
};

struct Queue {
  Decl* event = nullptr;
  std::string name;
};

struct Table {
  std::string name, module, member;
  std::vector<std::array<std::string, 3>> columns;  // Its shown name, its key, its type.
  std::string lets;
};

struct Entry {
  std::string name, body;
};

// A state var with `save "name"`: what molten-save@1 keeps, in the C++ saved() order.
struct Saved {
  std::string store, name, member, type;
};

struct World {
  std::vector<Table> tables;
  std::vector<Saved> saves;
  std::vector<std::string> members, start, pauses, rules, paused, apply, faces, draws, always, begin;
  std::vector<On> ons;
  std::vector<Queue> queues;
  std::vector<Entry> sends, spawns, actions, attachments;
  std::string box, box_name;
  bool ui = false;                    // The game is on the UI layer (M17).
  std::vector<std::string> ui_draws;  // Each screen's call into the layer `ui`.
  std::string ui_theme;               // The theme's lines, setting `t`, if this module has it.
  std::string ui_kit;                 // Its UI kit's line (M18), if it names one.
};

class Lowering {
 public:
  Lowering(Whole& whole, Module& module, const Reached& reached) : w_(whole), project_(whole.project), module_(module), reached_(reached) {}

  void run() {
    source_ = base_name(project_.files[module_.file].path);
    world.ui = on_ui_layer(project_);
    for (DeclP& d : module_.decls) {
      if (!kept(*d)) continue;
      if (d->kind == DK::Const) piece_const(*d);
      if (d->kind == DK::Fn) piece_fn(*d);
      if (d->kind == DK::TypeStruct && !d->stub) piece_type(*d);
      if (d->kind == DK::TypeEnum) piece_type(*d);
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
    }
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Kind && kept(*d) && reached_.partial.count(d.get()) == 0) piece_apply(*d, d->name + "s");
    }
    fill_world();
  }

  std::vector<NotLowered> skipped;
  std::vector<LowerProblem> problems;
  World world;

  std::string body() const { return fns_ + recipes_ + rules_ + spawns_ + entries_text_; }
  std::string checks() const {
    std::string out;
    for (const auto& c : checks_) out += c.second;
    return out;
  }
  std::vector<std::string> check_names() const {
    std::vector<std::string> out;
    for (const auto& c : checks_) out.push_back(c.first);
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

  void skip(const Span& span, const std::string& piece, const std::string& reason) { skipped.push_back({span, piece, reason}); }
  std::string pad(int depth) const { return std::string(static_cast<size_t>(depth) * 2, ' '); }
  std::string prefix() const { return prefix_of(module_.name); }
  std::string name_of(const Decl& d) {
    auto it = w_.home.find(&d);
    if (it == w_.home.end()) throw Unsupported{"`" + d.name + "` isn't top level"};
    return prefix_of(it->second->name) + d.name;
  }

  // --- Types ---

  static bool is_handle(const Decl& d) { return d.kind == DK::TypeStruct && d.members.empty(); }

  std::vector<std::pair<std::string, const Type*>> fields_of(Decl& d) {
    std::vector<std::pair<std::string, const Type*>> out;
    for (DeclP& f : d.members) {
      if (f->vtype != nullptr) out.emplace_back(f->name, f->vtype);
    }
    if (d.kind == DK::Event) {
      for (Param& p : d.params) out.emplace_back(p.name, p.resolved);
    }
    return out;
  }

  void need_type(Decl& d) {
    if (!w_.seen_types.insert(&d).second) return;
    std::string name = name_of(d);
    if (d.kind == DK::TypeEnum) {
      std::string names, members;
      for (size_t i = 0; i < d.names.size(); i += 1) {
        names += (i > 0 ? ", " : "") + js_string(d.names[i]);
        members += (i > 0 ? ", " : "") + d.names[i] + ": " + std::to_string(i);
      }
      w_.descriptors += "export const " + name + " = { " + members + " }\nexport const " + name + "$T = M.enumeration([" + names + "])\n";
      return;
    }
    if (is_handle(d)) {
      w_.descriptors += "// stub type " + d.name + ": the engine's own value, carried here as a handle.\nexport const " + name + "$T = M.handle\n";
      return;
    }
    std::string list, shape;
    for (auto& [field, type] : fields_of(d)) {
      std::string t = ty(type);
      list += (list.empty() ? "" : ", ") + ("[" + js_string(field) + ", " + t + "]");
      if (w_.typed) shape += (shape.empty() ? "" : "; ") + field + ": " + ann(type);
    }
    if (w_.typed) w_.aliases += "export type " + name + " = { " + shape + " }\n";
    w_.descriptors += "export const " + name + "$T = M.struct([" + list + "])\n";
  }

  // The type as a value the runtime walks.
  std::string ty(const Type* t) {
    switch (t->kind) {
      case TK::Bool: return "M.bool";
      case TK::Text: return "M.text";
      case TK::List: return "M.list(" + ty(t->elem) + ")";
      case TK::Int: return std::string("M.") + (t->is_signed ? "i" : "u") + std::to_string(t->bits);
      case TK::Float: return "M.real";
      case TK::Vec3: return "M.vec3";
      case TK::Struct:
      case TK::Enum:
        if (t->decl->kind != DK::TypeStruct && t->decl->kind != DK::TypeEnum && t->decl->kind != DK::Event) throw Unsupported{"`" + t->name + "` has no TS type yet"};
        need_type(*t->decl);
        return name_of(*t->decl) + "$T";
      case TK::Optional: return "M.opt(" + ty(t->elem) + ")";
      case TK::Array: return "M.arr(" + ty(t->elem) + ", " + std::to_string(t->size) + ")";
      case TK::Row: return "M.row";
      default: throw Unsupported{"`" + t->name + "` has no TS type yet"};
    }
  }

  // The type as TS writes it. Empty in plain JS.
  std::string ann(const Type* t) {
    switch (t->kind) {
      case TK::Bool: return "boolean";
      case TK::Text: return "string";
      case TK::List: case TK::Array: return "(" + ann(t->elem) + ")[]";
      case TK::Int: return t->bits == 64 ? "bigint" : "number";
      case TK::Float: return "number";
      case TK::Vec3: return "{ x: number; y: number; z: number }";
      case TK::Enum: return "number";
      case TK::Struct:
        ty(t);
        if (is_handle(*t->decl)) return "bigint";
        return name_of(*t->decl);
      case TK::Optional: return ann(t->elem) + " | null";
      default: return "any";
    }
  }

  std::string note(const Type* t) { return w_.typed ? ": " + ann(t) : ""; }
  std::string any() { return w_.typed ? ": any" : ""; }

  // --- Expressions ---

  std::string literal(const Expr& e) {
    const Type* t = e.type;
    if (t == nullptr) throw Unsupported{"an untyped literal"};
    if (t->kind == TK::Float) {
      std::string text = e.text;
      if (e.kind == EK::Int && text.rfind("0x", 0) == 0) text = hex_digits(text);
      if (t->rank == 1) {
        // The exact f32, not the double nearest the spelling.
        char out[64];
        std::snprintf(out, sizeof out, "%.17g", double(std::strtof(text.c_str(), nullptr)));
        return out;
      }
      return text;
    }
    if (t->kind != TK::Int) throw Unsupported{"a literal of type " + t->name};
    if (t->frac > 0) return std::to_string(fixed_raw(std::strtod(e.text.c_str(), nullptr), t->frac)) + (t->ranged ? "n" : "");
    return t->bits == 64 ? e.text + "n" : e.text;
  }

  bool small(const Type* t) { return is_int(t) && !wide(t); }

  // `text`, a value of `from`, as a value of `to`.
  std::string convert(const std::string& text, const Type* from, const Type* to) {
    if (from == to) return text;
    if (is_float(to)) {
      if (wide(from) && to->rank == 1) return "M.f32_of(" + text + ")";
      std::string number = wide(from) ? "Number(" + text + ")" : text;
      bool real = is_float(from);
      if (to->rank == 1 && !(real && from->rank == 1)) return "Math.fround(" + number + ")";
      return number;
    }
    if (to->kind != TK::Int) return text;
    if (is_float(from)) return to_int(text, to);
    if (from->bits == to->bits && from->is_signed == to->is_signed) return text;
    if (wide(to)) {
      if (wide(from)) return std::string(to->is_signed ? "M.i(" : "M.u(") + text + ")";
      return from->is_signed && !to->is_signed ? "M.u(BigInt(" + text + "))" : "BigInt(" + text + ")";
    }
    if (wide(from)) return "Number(BigInt.as" + std::string(to->is_signed ? "Int" : "Uint") + "N(" + std::to_string(to->bits) + ", " + text + "))";
    if (from->bits < to->bits && (!from->is_signed || to->is_signed)) return text;
    return wrapped(to, text);
  }

  std::string to_int(const std::string& text, const Type* to) {
    if (wide(to)) return std::string(to->is_signed ? "M.to_i64(" : "M.to_u64(") + text + ")";
    if (to->bits == 32) return "(" + text + (to->is_signed ? " | 0)" : " >>> 0)");
    return wrapped(to, "(" + text + " | 0)");
  }

  std::string as(const Expr& e, const Type* want, int parent) {
    if (want != nullptr && want->ranged && !want->write.empty() && written_past(e, want)) {
      std::string v = e.type == want || wide(e.type) ? expr(e, 0) : convert(expr(e, kPrimary), e.type, project_.types->i64());
      std::string low = exact_text(want->lo) + "n", high = exact_text(want->hi) + "n";
      if (want->write == "wraps") return "M.wrap_range(" + v + ", " + low + ", " + high + ")";
      return "M.bmin(M.bmax(" + v + ", " + low + "), " + high + ")";
    }
    if (e.type == want || want == nullptr || !is_numeric(want) || !is_numeric(e.type)) return expr(e, parent);
    std::string same = convert("x", e.type, want);
    if (same == "x") return expr(e, parent);
    return convert(expr(e, kPrimary), e.type, want);
  }

  std::string test(const Expr& e, int parent) {
    if (e.type != nullptr && e.type->kind == TK::Optional) return "(" + expr(e, kEq + 1) + " !== null)";
    return expr(e, parent);
  }

  std::string name_expr(const Expr& e) {
    switch (e.ref) {
      case Ref::Local:
      case Ref::Param:
        if (in_part_ && e.text == "identity") return "identity_";
        if (in_recipe_ && e.text == "identity") return "identity()";
        return js_name(e.text, in_rule_);
      case Ref::Const:
        return const_name(e);
      case Ref::Stub:
        return stub_const(*e.decl);
      case Ref::Enum:
        ty(e.type);
        return name_of(*e.type->decl) + "." + e.text;
      case Ref::Member:
        if (e.decl == nullptr && !row_face_.empty()) return row_face_ + "." + e.text + "[i]";
        return member_read(e);
      case Ref::Builtin:
        if (e.text == "any") {
          if (is_float(e.type)) return e.type->rank == 1 ? "Math.fround(sample.real())" : "sample.real()";
          return "sample.int(" + std::to_string(e.type->bits) + ", " + (e.type->is_signed ? "true" : "false") + ")";
        }
        if (e.text == "unit") return "sample.direction()";
        if (e.text == "TICK" && e.type->frac > 0) return std::to_string(fixed_raw(120, e.type->frac));
        if (e.text == "TICK") return wide(e.type) ? "120n" : "120";
        if (e.text == "inf") return "Infinity";
        if (e.text == "nan") return "NaN";
        if (e.text == "zeros") return "M.zero(" + ty(e.type) + ")";
        if (e.text == "tick") {
          uses_tick_ = true;
          return convert("tick", project_.types->i64(), e.type);
        }
        if (e.text == "now") {
          w_.live = true;
          return "live$.now()";
        }
        throw Unsupported{"`" + e.text + "` has no TS yet"};
      default:
        throw Unsupported{"`" + e.text + "` has no TS yet"};
    }
  }

  std::string const_name(const Expr& e) {
    if (e.decl == nullptr) throw Unsupported{"reads a const with no declaration"};
    return name_of(*e.decl);
  }

  std::string column(const std::string& name, const Type* type) {
    if (!in_rule_) throw Unsupported{"a row field outside a rule"};
    read_columns_.insert(name);
    if (std::find(rule_columns_.begin(), rule_columns_.end(), name) == rule_columns_.end()) rule_columns_.push_back(name);
    (void)type;
    return "t." + name + "[r]";
  }

  std::string state_read(Decl& state, const Expr& e) {
    Decl* m = nullptr;
    for (DeclP& d : state.members) {
      if (d->name == e.text && (d->kind == DK::Var || d->kind == DK::Let)) m = d.get();
    }
    if (m == nullptr) throw Unsupported{"`" + format_expr(e) + "` isn't a value of that state"};
    if (cur_kind_ == &state) {
      if (m->kind == DK::Let) return let_read(*m);
      return column(e.text, m->vtype);
    }
    if (m->kind != DK::Var) throw Unsupported{"a state's let is read inside its own module's state and screens, so far"};
    if (std::find(rule_states_.begin(), rule_states_.end(), &state) == rule_states_.end()) rule_states_.push_back(&state);
    auto& columns = tables_[state.name + "s"];
    if (std::find(columns.begin(), columns.end(), e.text) == columns.end()) columns.push_back(e.text);
    return "state_" + state.name + "." + e.text + "[0]";
  }

  std::string member_read(const Expr& e) {
    Decl* m = e.decl;
    if (m == nullptr) throw Unsupported{"a query column"};
    switch (m->kind) {
      case DK::Var:
      case DK::In:
      case DK::Key:
        return column(e.text, m->vtype);
      case DK::Let:
        return let_read(*m);
      case DK::Art:
        return column(e.text, nullptr);
      default:
        throw Unsupported{"reads `" + e.text + "` whole"};
    }
  }

  // A let becomes a local at the top of the loop. A read after this rule wrote something it reads is refused, as it is in C++.
  std::string let_read(Decl& m) {
    std::string name = js_name(m.name, true);
    auto it = hoisted_.find(&m);
    if (it == hoisted_.end()) {
      std::set<std::string> outer = std::move(read_columns_);
      read_columns_.clear();
      int saved = indent_;
      indent_ = 2;
      bool query = m.vtype->kind == TK::Query;
      std::string value = query ? query_rows(*m.value) : as(*m.value, m.vtype, 0);
      indent_ = saved;
      prelude_ += pad(2) + "const " + name + " = " + value + "\n";
      it = hoisted_.emplace(&m, read_columns_).first;
      read_columns_ = std::move(outer);
    }
    for (const std::string& column : it->second) {
      read_columns_.insert(column);
      if (written_.count(column) != 0) throw Unsupported{"reads let `" + m.name + "` after writing `" + column + "`, which it reads"};
    }
    return name;
  }

  std::string query_rows(const Expr& e) {
    if (e.kind == EK::Name && e.ref == Ref::Member && e.decl != nullptr && e.decl->kind == DK::Let) return let_read(*e.decl);
    if (e.kind == EK::Name && e.ref == Ref::Face && e.decl != nullptr) return "M.every(" + face_param(*e.decl) + ".count)";
    if (e.kind != EK::Call || e.ref != Ref::Method) throw Unsupported{"`" + format_expr(e) + "` isn't a query lowered yet"};
    const Expr& callee = *e.kids[0];
    const Expr& base = *callee.kids[0];
    if (callee.text == "near") {
      if (base.kind != EK::Name || base.ref != Ref::Face || base.decl == nullptr) throw Unsupported{"near runs on a face"};
      std::string face = face_param(*base.decl);
      std::string place = face_place(*base.decl);
      return "M.near(" + face + ".count, (i" + any() + ") => " + face + "." + place + ", " + as(*e.kids[1], project_.types->vec3(), 0) + ", " + as(*e.kids[2], project_.types->num(), 0) + ")";
    }
    if (callee.text == "where") {
      if (query_face_.count(&base) == 0) query_face_[&base] = query_base(base);
      std::string saved = row_face_;
      row_face_ = query_face_[&base];
      std::string held = expr(*e.kids[1], 0);
      row_face_ = saved;
      return "M.where(" + query_rows(base) + ", (i" + any() + ") => " + held + ")";
    }
    throw Unsupported{"query `" + callee.text + "` isn't lowered yet"};
  }

  std::string query_base(const Expr& e) {
    const Expr* at = &e;
    while (at->kind == EK::Call) at = at->kids[0]->kids[0].get();
    if (at->kind == EK::Name && at->ref == Ref::Face) return face_param(*at->decl);
    if (at->kind == EK::Name && at->ref == Ref::Member && at->decl != nullptr && at->decl->kind == DK::Let) return query_base(*at->decl->value);
    throw Unsupported{"can't tell which face this query reads"};
  }

  std::string face_param(Decl& face) {
    const bool foreign = w_.home[&face] != &module_;
    if (foreign && (cur_kind_ == nullptr || !cur_kind_->behaviour)) throw Unsupported{"reads face `" + face.name + "` from another module"};
    std::string name;
    for (char c : face.name) name += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    if (foreign) {
      // Keep the existing local spelling; imported aliases encode the exact module and face identities.
      auto hex = [](const std::string& text) {
        std::string out;
        for (unsigned char c : text) { out += "0123456789abcdef"[c >> 4]; out += "0123456789abcdef"[c & 15]; }
        return out;
      };
      name = "face_" + hex(w_.home[&face]->name) + "_" + hex(face.name);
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
    art_fields_[out] = length ? base + ".length" : base + "." + e.text;
    return true;
  }

  std::string art_dots(const Expr& e) {
    if (e.kind == EK::Name) return "";
    return art_dots(*e.kids[0]) + "." + e.text;
  }

  std::vector<std::string> arg_list(const Expr& e) {
    const std::vector<Param>& params = e.decl->params;
    std::vector<std::string> args(params.size());
    size_t skip_first = e.receiver ? 1 : 0;
    if (e.receiver) args[0] = expr(*e.kids[0]->kids[0], 0);
    for (size_t i = 1; i < e.kids.size(); i += 1) {
      size_t slot = i - 1 + skip_first;
      const std::string& named = e.arg_names[i - 1];
      if (!named.empty()) {
        for (size_t k = 0; k < params.size(); k += 1) {
          if (params[k].name == named) slot = k;
        }
      }
      if (e.arg_mut[i - 1]) throw Unsupported{"a `mut` argument has no TS yet: only stubs take one, and a host would have to hand the value back"};
      args[slot] = as(*e.kids[i], params[slot].resolved, 0);
    }
    return args;
  }

  std::string call_args(const Expr& e) {
    std::string out;
    std::vector<std::string> args = arg_list(e);
    for (size_t i = 0; i < args.size(); i += 1) out += (i > 0 ? ", " : "") + (args[i].empty() ? std::string("undefined") : args[i]);
    return out;
  }

  bool saw_known_ = false;  // A tool build: this rule has a `known`, so its loop says which row it's on.

  // Math.floor and friends need a number and give a whole one, so `to_int` keeps its one spelling.
  std::string real_word(const Expr& e, const std::string& src) {
    if (e.word == "floor") return "Math.floor(" + src + ")";
    if (e.word == "ceil") return "Math.ceil(" + src + ")";
    if (e.word == "round") return "M.round(" + src + ")";
    return src;
  }

  std::string limit(long long v, bool big) { return std::to_string(v) + (big ? "n" : ""); }
  std::string limit(const Type* t, bool high, bool big) {
    Bounds b = bounds_of(t);
    return exact_text(high ? b.hi : b.lo) + (big ? "n" : "");
  }

  // A conversion of `src`, a value of the type its argument has (a number, if that's real). `e.word` says what it does.
  std::string cast_text(const Expr& e, const std::string& src) {
    const Expr& x = *e.kids[1];
    const Type* from = x.type;
    const Type* to = e.type;
    const std::string& word = e.word;
    if (word == "bits") {
      if (is_float(from)) {
        std::string word_of = std::string(from->rank == 1 ? "M.f32_bits(" : "M.f64_bits(") + src + ")";
        return wrapped(to, word_of);
      }
      if (is_float(to)) return std::string(to->rank == 1 ? "M.bits_f32(" : "M.bits_f64(") + src + ")";
      return wrapped(to, src);
    }
    int by = to->frac - from->frac;
    bool small_from = !wide(from);
    if (word == "clamp") {
      if (is_float(from)) {
        if (to->frac > 0) return "M.clamp_fixed(" + src + ", " + std::to_string(to->frac) + ")";
        return wide(to) ? "M.clamp_real64(" + src + ", " + limit(to, false, true) + ", " + limit(to, true, true) + ")" : "M.clamp_real(" + src + ", " + limit(to, false, false) + ", " + limit(to, true, false) + ")";
      }
      bool big = wide(to) || wide(from);
      std::string value = src;
      if (to->frac > 0 && from->frac == 0) {
        // Whole numbers to steps, with the sum on BigInt where a number could round.
        value = "(" + (wide(from) ? src : "BigInt(" + src + ")") + " * " + std::to_string(1 << to->frac) + "n)";
        big = true;
      } else if (by > 0) value = "(" + src + " * " + std::to_string(1 << by) + (wide(from) ? "n)" : ")");
      else if (by < 0) value = "(" + src + " >> " + std::to_string(-by) + (wide(from) ? "n)" : ")");
      std::string out = "M.clamp_int(" + value + ", " + limit(to, false, big) + ", " + limit(to, true, big) + ")";
      if (wide(to)) return "BigInt(" + out + ")";
      return big ? "Number(" + out + ")" : out;
    }
    if (is_float(from) && to->frac > 0) return "M.to_fixed(" + src + ", " + std::to_string(to->frac) + ")";
    if (is_float(from) && is_int(to)) return to_int(real_word(e, src), to);
    if (from->frac > 0 && is_float(to) && wide(from)) return to->rank == 1 ? "Math.fround(M.f32_of(" + src + ") / " + std::to_string(1 << from->frac) + ")" : "(Number(" + src + ") / " + std::to_string(1 << from->frac) + ")";
    if (from->frac > 0 && is_float(to)) return "(" + src + " / " + std::to_string(1 << from->frac) + ")";
    if (by != 0 && is_int(to) && is_int(from) && from->ranged) {
      if (by > 0) return convert("(" + src + " * " + std::to_string(1 << by) + "n)", project_.types->i64(), to);
      static const std::map<std::string, int> how = {{"ceil", 1}, {"trunc", 2}, {"round", 3}, {"near", 4}};
      auto hit = how.find(word);
      std::string down = hit != how.end() ? "M.bstep_down(" + src + ", " + std::to_string(-by) + ", " + std::to_string(hit->second) + ")" : "(" + src + " >> " + std::to_string(-by) + "n)";
      return convert(down, project_.types->i64(), to);
    }
    if (by != 0 && is_int(to) && is_int(from)) {
      if (by > 0) return wrapped(to, (small_from ? src : convert(src, from, project_.types->i32())) + " * " + std::to_string(1 << by));
      static const std::map<std::string, int> how = {{"ceil", 1}, {"trunc", 2}, {"round", 3}, {"near", 4}};
      auto hit = how.find(word);
      std::string down = hit != how.end() ? "M.step_down(" + src + ", " + std::to_string(-by) + ", " + std::to_string(hit->second) + ")" : src + " >> " + std::to_string(-by);
      return wide(to) ? wrapped(to, "BigInt(" + down + ")") : wrapped(to, down);
    }
    return convert(src, from, to);
  }

  std::string call_expr(const Expr& e) {
    switch (e.ref) {
      case Ref::Cast: {
        const Expr& x = *e.kids[1];
        if (x.type->kind == TK::Enum) return wide(e.type) ? "BigInt(" + expr(x, 0) + ")" : expr(x, 0);
        if (x.type->kind == TK::Bool) return wide(e.type) ? "(" + expr(x, kTernary + 1) + " ? 1n : 0n)" : "(" + expr(x, kTernary + 1) + " ? 1 : 0)";
        if (!is_numeric(e.type) || !is_numeric(x.type)) return expr(x, 0);
        std::string src = is_float(x.type) ? as(x, project_.types->f64(), kPrimary) : expr(x, kPrimary);
        if (e.word != "known" || !reached_.tools) return cast_text(e, src);
        // In a run, a miss is reported. Shipped, it's the same conversion with no check.
        saw_known_ = true;
        const std::string& path = project_.files[size_t(e.span.file)].path;
        return "((x_) => M.known(" + cast_text(e, "x_") + ", x_, " + std::to_string(x.type->frac) + ", " + std::to_string(e.type->frac) + ", " + js_string(path.substr(path.rfind('/') + 1) + ":" + std::to_string(e.span.line) + ": " + format_expr(e)) + "))(" + src + ")";
      }
      case Ref::Fn:
        return name_of(*e.decl) + "(" + call_args(e) + ")";
      case Ref::Build: {
        if (e.decl == nullptr) {
          std::string names[3] = {"x", "y", "z"};
          std::string out = "{ ";
          for (size_t i = 1; i < e.kids.size(); i += 1) out += (i > 1 ? ", " : "") + names[i - 1] + ": " + as(*e.kids[i], project_.types->f64(), 0);
          return "(" + out + " })";
        }
        ty(e.type);
        std::vector<std::string> args = arg_list(e);
        std::string out;
        for (size_t i = 0; i < args.size(); i += 1) out += (i > 0 ? ", " : "") + e.decl->params[i].name + ": " + (args[i].empty() ? "M.zero(" + ty(e.decl->params[i].resolved) + ")" : args[i]);
        return "({ " + out + " })";
      }
      case Ref::Stub:
        return stub_call(*e.decl, call_args(e));
      case Ref::Builtin:
        return builtin(e);
      case Ref::Space:
        return name_of(*e.decl) + "$space(" + call_args(e) + ")";
      case Ref::Method:
        return row_query(e);
      default:
        throw Unsupported{"`" + format_expr(*e.kids[0]) + "` has no TS yet"};
    }
  }

  std::string row_query(const Expr& e) {
    const Expr& callee = *e.kids[0];
    const Expr& base = *callee.kids[0];
    if (callee.text == "get") {
      if (base.kind != EK::Name || base.ref != Ref::Face || base.decl == nullptr) throw Unsupported{"get runs on a face"};
      return "M.get_row(" + face_param(*base.decl) + ", " + expr(*e.kids[1], 0) + ")";
    }
    if (callee.text == "first" || callee.text == "closest") {
      const Expr& arrow = *e.kids[1];
      std::string bind = js_name(arrow.bind, in_rule_);
      std::string value = callee.text == "first" ? test(*arrow.kids[0], 0) : as(*arrow.kids[0], project_.types->f64(), 0);
      return "M." + callee.text + "_row(" + query_base(base) + ", " + query_rows(base) + ", (" + bind + any() + ") => " + value + ")";
    }
    throw Unsupported{"`" + callee.text + "` isn't a row query"};
  }

  void need_stub(Decl& d) {
    d.vtype = d.vtype != nullptr ? d.vtype : project_.types->void_type();
    if (std::find(w_.stubs.begin(), w_.stubs.end(), &d) == w_.stubs.end()) w_.stubs.push_back(&d);
    if (d.vtype->kind != TK::Void && d.vtype->kind != TK::Any) ty(d.vtype);
  }

  std::string stub_const(Decl& d) {
    need_stub(d);
    return "host[" + js_string(d.name) + "]";
  }

  std::string stub_call(Decl& d, const std::string& args) {
    need_stub(d);
    return "host[" + js_string(d.name) + "](" + args + ")";
  }

  std::string real_call(const char* name, const Expr& e, const Type* t) {
    std::string inner = std::string(name) + "(" + expr(*e.kids[1], 0) + ")";
    return t->kind == TK::Float && t->rank == 1 ? "Math.fround(" + inner + ")" : inner;
  }

  std::string builtin(const Expr& e) {
    const std::string& name = e.text;
    const Type* t = e.type;
    if (name == "entropy") {
      w_.live = true;
      return "live$.entropy()";
    }
    if (name == "round") {
      std::string inner = "M.round(" + as(*e.kids[1], project_.types->f64(), 0) + ")";
      return is_int(t) ? to_int(inner, t) : convert(inner, project_.types->f64(), t);
    }
    if (name == "min" || name == "max") {
      std::string args;
      for (size_t i = 1; i < e.kids.size(); i += 1) args += (i > 1 ? ", " : "") + as(*e.kids[i], t, 0);
      if (wide(t)) return std::string(name == "min" ? "M.bmin(" : "M.bmax(") + args + ")";
      return std::string(name == "min" ? "Math.min(" : "Math.max(") + args + ")";
    }
    if (name == "clamp") {
      std::string x = as(*e.kids[1], t, 0), low = as(*e.kids[2], t, 0), high = as(*e.kids[3], t, 0);
      if (wide(t)) return "M.bmin(M.bmax(" + x + ", " + low + "), " + high + ")";
      return "Math.min(Math.max(" + x + ", " + low + "), " + high + ")";
    }
    if (name == "mix" || name == "wrap") {
      std::string args;
      for (size_t i = 1; i < e.kids.size(); i += 1) args += (i > 1 ? ", " : "") + as(*e.kids[i], t, 0);
      if (name == "mix") return std::string(t->kind == TK::Float && t->rank == 1 ? "M.mixf(" : "M.mix(") + args + ")";
      // Through the type: a negative count can step past its lowest value, and `-5 % 5` is -0 in JS.
      return wrapped(t, "M.wrap(" + args + ")");
    }
    if (name == "div" || name == "rem") return wrapped(t, "M." + name + "(" + as(*e.kids[1], t, 0) + ", " + as(*e.kids[2], t, 0) + ")");
    if (name == "clz") return "M.clz(" + expr(*e.kids[1], 0) + ", " + std::to_string(e.kids[1]->type->bits) + ")";
    if (name == "rotl") return wrapped(t, "M.rotl(" + expr(*e.kids[1], 0) + ", " + expr(*e.kids[2], 0) + ", " + std::to_string(t->bits) + ")");
    if (name == "datan2" || name == "dpow" || name == "dhypot") {
      std::string out = "M." + name + "(";
      for (size_t i = 1; i < e.kids.size(); i += 1) out += (i > 1 ? ", " : "") + expr(*e.kids[i], 0);
      return out + ")";
    }
    if (name == "code_at") return "M.code_at(" + expr(*e.kids[1], 0) + ", " + expr(*e.kids[2], 0) + ")";
    if (name == "utf16_at") return "M.utf16_at(" + expr(*e.kids[1], 0) + ", " + expr(*e.kids[2], 0) + ")";
    if (name == "utf16_size") return "(" + expr(*e.kids[1], 0) + ").length";
    if (name == "floor") return real_call("Math.floor", e, t);
    if (name == "ceil") return real_call("Math.ceil", e, t);
    if (name == "sqrt") return real_call("Math.sqrt", e, t);
    if (name == "abs") {
      if (is_float(t)) return "Math.abs(" + expr(*e.kids[1], 0) + ")";
      if (wide(t)) return "M.i(M.bmax(" + expr(*e.kids[1], 0) + ", -" + expr(*e.kids[1], kPrimary) + "))";
      return wrapped(t, "Math.abs(" + expr(*e.kids[1], 0) + ")");
    }
    return "M." + name + "(" + expr(*e.kids[1], 0) + ")";
  }

  std::string text_with_holes(const Expr& e) {
    std::string quoted = e.text.substr(1, e.text.size() - 2), out = "(\"\"", run;
    size_t part = 0;
    for (size_t i = 0; i < quoted.size(); i += 1) {
      if (quoted[i] != '{') {
        run += quoted[i];
        continue;
      }
      size_t close = quoted.find('}', i);
      if (part >= e.parts.size() || close == std::string::npos) throw Unsupported{"a hole in this text"};
      if (!run.empty()) out += " + " + js_string(run);
      run.clear();
      out += " + M.shown(" + expr(*e.parts[part], 0) + ")";
      part += 1;
      i = close;
    }
    if (!run.empty()) out += " + " + js_string(run);
    return out + ")";
  }

  std::string one_of(const Type* t) { return wide(t) ? "1n" : "1"; }

  std::string counted(const Expr& e, const std::string& var, const std::string& type_note, const std::string& head, const std::string& step, const std::string& result, int inner_indent) {
    (void)type_note;
    std::string out = "(() => {\n" + head;
    out += pad(inner_indent) + "for (let " + var + " = " + expr(*e.kids[0], 0) + "; " + var + " < " + expr(*e.kids[1], kCompare + 1) + "; " + var + " += " + one_of(e.kids[0]->type) + ") {\n";
    out += pad(inner_indent + 1) + step + "\n" + pad(inner_indent) + "}\n" + pad(inner_indent) + "return " + result + "\n" + pad(indent_) + "})()";
    return out;
  }

  std::string fold_body(const Expr& e, bool plain, int inner_indent) {
    fold_depth_ += 1;
    int saved = indent_;
    indent_ = inner_indent + 1;
    std::string body = plain ? expr(*e.kids[2], 0) : as(*e.kids[2], e.type, kPrimary);
    indent_ = saved;
    fold_depth_ -= 1;
    return body;
  }

  std::string build_fold(const Expr& e) {
    std::string acc = "total_" + std::to_string(fold_depth_) + "_";
    std::string var = js_name(e.bind, in_rule_);
    int inner = indent_ + 1;
    bool lists = e.text == "list" || e.text == "join";
    std::string body = fold_body(e, lists, inner);
    std::string head = pad(inner) + (lists ? "const " + acc + (w_.typed ? ": any[]" : "") + " = []\n" : "let " + acc + " = " + (e.text == "least" ? "Infinity" : "-Infinity") + "\n");
    std::string step;
    if (e.text == "list") step = acc + ".push(" + body + ")";
    if (e.text == "join") step = "for (const part_ of " + body + ") " + acc + ".push(part_)";
    if (e.text == "least") step = acc + " = Math.min(" + acc + ", " + body + ")";
    if (e.text == "most") step = acc + " = Math.max(" + acc + ", " + body + ")";
    return counted(e, var, "", head, step, acc, inner);
  }

  std::string carry_fold(const Expr& e) {
    std::string var = js_name(e.bind, in_rule_);
    std::string acc = js_name(e.acc, in_rule_);
    int inner = indent_ + 1;
    std::string start = as(*e.kids[3], e.type, 0);
    std::string body = fold_body(e, false, inner);
    std::string turn = acc + "_next_";
    std::string head = pad(inner) + "let " + acc + note(e.type) + " = " + start + "\n";
    return counted(e, var, "", head, acc + " = " + body, acc, inner);
  }

  std::string fold(const Expr& e, const std::string& seed) {
    if (e.text == "fold") return carry_fold(e);
    if (e.text != "sum" && e.text != "product") return build_fold(e);
    std::string acc = fold_depth_ == 0 ? "total_" : "total_" + std::to_string(fold_depth_) + "_";
    std::string start = seed;
    bool fixed = e.text == "product" && e.type->frac > 0;
    if (start.empty()) start = fixed ? std::to_string(1 << e.type->frac) : zero_text(e.type, e.text == "sum" ? "0" : "1");
    std::string var = js_name(e.bind, in_rule_);
    int inner = indent_ + 1;
    std::string body = fold_body(e, false, inner);
    std::string head = pad(inner) + "let " + acc + " = " + start + "\n";
    std::string step = fixed ? "M.qmul(" + acc + ", " + body + ", " + std::to_string(e.type->frac) + ")" : arith(e.text == "sum" ? "+" : "*", acc, body, e.type);
    return counted(e, var, "", head, acc + " = " + step, acc, inner);
  }

  std::string zero_text(const Type* t, const std::string& digit) { return wide(t) ? digit + "n" : digit; }

  // a op b in type t: exact on doubles, rounded on f32, wrapped on integers.
  std::string arith(const std::string& op, const std::string& a, const std::string& b, const Type* t) {
    if (t->kind == TK::Float) {
      std::string text = a + " " + op + " " + b;
      return t->rank == 1 ? "Math.fround(" + text + ")" : "(" + text + ")";
    }
    if (op == "*" && !wide(t)) return t->bits == 32 && t->is_signed ? "Math.imul(" + a + ", " + b + ")" : wrapped(t, "Math.imul(" + a + ", " + b + ")");
    return wrapped(t, a + " " + op + " " + b);
  }

  std::string binary(const Expr& e, int parent) {
    const std::string& op = e.text;
    const Expr& l = *e.kids[0];
    const Expr& r = *e.kids[1];
    const Type* t = e.type;
    if (op == "and") return wrap_if(kAnd < parent, test(l, kAnd) + " && " + test(r, kAnd + 1));
    if (op == "or") return wrap_if(kOr < parent, test(l, kOr) + " || " + test(r, kOr + 1));
    if (op == "==" || op == "!=") {
      std::string js = op == "==" ? "===" : "!==";
      if (r.kind == EK::None && r.ref != Ref::Enum) return wrap_if(kEq < parent, expr(l, kEq) + " " + js + " null");
      const Type* shared = wider(l.type, r.type);
      return wrap_if(kEq < parent, as(l, shared, kEq) + " " + js + " " + as(r, shared, kEq + 1));
    }
    if (op == "<" || op == "<=" || op == ">" || op == ">=") {
      const Type* shared = wider(l.type, r.type);
      return wrap_if(kCompare < parent, as(l, shared, kCompare) + " " + op + " " + as(r, shared, kCompare + 1));
    }
    if (op == "^") {
      std::string a = as(l, t, 0), b = as(r, project_.types->i32(), 0);
      if (is_int(t)) return "M.ipow(" + a + ", " + b + ", " + one_of(t) + ", (x" + any() + ", y" + any() + ") => " + arith("*", "x", "y", t) + ")";
      return std::string(t->rank == 1 ? "M.powf(" : "M.pow(") + a + ", " + b + ")";
    }
    if (op == "&" || op == "|" || op == "xor") {
      std::string sym = op == "xor" ? "^" : op;
      std::string text = "(" + as(l, t, kPrimary) + " " + sym + " " + as(r, t, kPrimary) + ")";
      return !wide(t) && t->bits == 32 && !t->is_signed ? "(" + text + " >>> 0)" : text;
    }
    if (op == "<<" || op == ">>") {
      std::string a = as(l, t, kPrimary), n = as(r, project_.types->i32(), kPrimary);
      if (wide(t)) {
        std::string count = "BigInt(" + n + " & 63)";
        return op == "<<" ? wrapped(t, a + " << " + count) : "(" + a + " >> " + count + ")";
      }
      std::string count = "(" + n + " & " + std::to_string(t->bits - 1) + ")";
      if (op == "<<") return wrapped(t, a + " << " + count);
      return "(" + a + (t->is_signed ? " >> " : " >>> ") + count + ")";
    }
    if (t->kind == TK::Int && t->frac > 0 && (op == "*" || op == "/")) {
      if (t->ranged) return std::string(op == "*" ? "M.rmul(" : "M.rdiv(") + as(l, t, 0) + ", " + as(r, t, 0) + ", " + std::to_string(t->frac) + ")";
      return std::string(op == "*" ? "M.qmul(" : "M.qdiv(") + as(l, t, 0) + ", " + as(r, t, 0) + ", " + std::to_string(t->frac) + ")";
    }
    if (t->kind == TK::Vec3) {
      const Type* num = project_.types->f64();
      if (op == "+") return "M.vadd(" + expr(l, 0) + ", " + expr(r, 0) + ")";
      if (op == "-") return "M.vsub(" + expr(l, 0) + ", " + expr(r, 0) + ")";
      if (op == "/") return "M.vdiv(" + expr(l, 0) + ", " + as(r, num, 0) + ")";
      if (l.type->kind == TK::Vec3) return "M.vmul(" + expr(l, 0) + ", " + as(r, num, 0) + ")";
      return "M.smul(" + as(l, num, 0) + ", " + expr(r, 0) + ")";
    }
    if (r.kind == EK::Fold && ((op == "*" && r.text == "product") || (op == "+" && r.text == "sum"))) {
      return fold(r, as(l, r.type, 0));
    }
    if (op == "/" && (is_int(l.type) || is_int(r.type))) {
      if (is_int(t)) throw Unsupported{"integer division has no TS yet"};
      return arith("/", as(l, t, kMul), as(r, t, kMul + 1), t);
    }
    int prec = op == "+" || op == "-" ? kAdd : kMul;
    if (t->kind == TK::Float && t->rank != 1) return wrap_if(prec < parent, as(l, t, prec) + " " + op + " " + as(r, t, prec + 1));
    return arith(op, as(l, t, prec), as(r, t, prec + 1), t);
  }

  const Type* wider(const Type* a, const Type* b) {
    if (!is_numeric(a) || !is_numeric(b)) return nullptr;
    return widens_to(a, b) ? b : a;
  }

  std::string expr(const Expr& e, int parent) { return expr_plain(e, parent); }

  std::string expr_plain(const Expr& e, int parent) {
    switch (e.kind) {
      case EK::Int:
      case EK::Float:
        return literal(e);
      case EK::Str:
        if (!e.parts.empty()) return text_with_holes(e);
        return e.text;
      case EK::Bool:
        return e.text;
      case EK::None:
        if (e.ref == Ref::Enum) {
          ty(e.type);
          return name_of(*e.type->decl) + ".none";
        }
        return "null";
      case EK::Name:
        return name_expr(e);
      case EK::Field: {
        if (e.ref == Ref::Stub) return stub_const(*e.decl);
        if (e.ref == Ref::Const) return const_name(e);
        if (e.kids[0]->kind == EK::Name && e.kids[0]->ref == Ref::State && e.kids[0]->decl != nullptr) return state_read(*e.kids[0]->decl, e);
        std::string path;
        if (art_path(e, path)) return column(path, e.type);
        if (e.kids[0]->kind == EK::Self) return member_read(e);
        const Type* held = e.kids[0]->type;
        if (held != nullptr && held->kind == TK::Row) {
          std::string row = expr(*e.kids[0], kPrimary);
          return row + ".face." + e.text + "[" + row + ".i]";
        }
        if (held != nullptr && held->kind == TK::Query && e.text == "count") return query_rows(*e.kids[0]) + ".length";
        if (held != nullptr && (held->kind == TK::List || held->kind == TK::Array) && e.text == "count") return expr(*e.kids[0], kPrimary) + ".length";
        return expr(*e.kids[0], kPrimary) + "." + e.text;
      }
      case EK::InRange: {
        const Type* shared = wider(e.kids[0]->type, wider(e.kids[1]->type, e.kids[2]->type));
        return "M.in_range(" + as(*e.kids[0], shared, 0) + ", " + as(*e.kids[1], shared, 0) + ", " + as(*e.kids[2], shared, 0) + ")";
      }
      case EK::Index:
        return expr(*e.kids[0], kPrimary) + "[" + index_of(*e.kids[1]) + "]";
      case EK::Call:
        return wrap_if(e.ref == Ref::Build && false, call_expr(e));
      case EK::Unary:
        if (e.text == "!") return wrap_if(kUnary < parent, "!" + test(*e.kids[0], kUnary));
        if (e.type->kind == TK::Int) return wrapped(e.type, "-" + as(*e.kids[0], e.type, kPrimary));
        if (e.type->kind == TK::Vec3) return "M.vneg(" + expr(*e.kids[0], 0) + ")";
        return wrap_if(true, "-" + expr(*e.kids[0], kPrimary));
      case EK::Binary:
        return binary(e, parent);
      case EK::If: {
        const Expr& valued = *e.kids[e.kids[1]->kind == EK::None ? 2 : 1];
        bool optional = e.kids[1]->kind == EK::None || e.kids[2]->kind == EK::None;
        const auto arm = [&](const Expr& a, int level) { return a.kind == EK::None ? std::string("null") : optional ? as(a, valued.type, 0) : as(a, e.type, level); };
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
        throw Unsupported{"`" + format_expr(e) + "` has no TS yet"};
    }
  }

  std::string index_of(const Expr& e) { return wide(e.type) ? "Number(" + expr(e, 0) + ")" : expr(e, 0); }

  // --- Statements ---

  void block(const Block& b, int depth, std::string& out) {
    for (const StmtP& s : b.stmts) stmt(*s, depth, out);
  }

  std::string root_column(const Expr& e) {
    const Expr* root = &e;
    while (root->kind == EK::Field || root->kind == EK::Index || root->kind == EK::Paren) root = root->kids[0].get();
    return root->kind == EK::Name && root->ref == Ref::Member ? root->text : "";
  }

  void stmt(const Stmt& s, int depth, std::string& out) {
    stmt_body(s, depth, out);
    written_.insert(pending_writes_.begin(), pending_writes_.end());
    pending_writes_.clear();
  }

  // A write to a part of a value makes the new value, from the outside in, and puts it where the old one was.
  std::string write_to(const Expr& target, const std::string& value) {
    if (target.kind == EK::Paren) return write_to(*target.kids[0], value);
    if (target.kind == EK::Index) return write_to(*target.kids[0], "M.with_item(" + expr(*target.kids[0], 0) + ", " + index_of(*target.kids[1]) + ", " + value + ")");
    bool part_of = target.kind == EK::Field && target.kids[0]->kind != EK::Self && !(target.kids[0]->kind == EK::Name && target.kids[0]->ref == Ref::State);
    if (part_of) return write_to(*target.kids[0], "{ ..." + expr(*target.kids[0], kPrimary) + ", " + target.text + ": " + value + " }");
    return expr(target, 0) + " = " + value;
  }

  void stmt_body(const Stmt& s, int depth, std::string& out) {
    indent_ = depth;
    switch (s.kind) {
      case SK::Let:
        out += pad(depth) + "const " + js_name(s.name, in_rule_) + " = " + expr(*s.a, 0) + "\n";
        break;
      case SK::Return:
        out += pad(depth) + "return " + as(*s.a, current_ret_, 0) + "\n";
        break;
      case SK::Assign:
        out += pad(depth) + write_to(*s.a, as(*s.b, s.a->type, 0)) + "\n";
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
          std::string name = js_name(s.name, in_rule_);
          std::string rows = query_rows(*s.a);
          out += pad(depth) + "for (const " + name + "at of " + rows + ") {\n";
          out += pad(depth + 1) + "const " + name + " = { face: " + query_base(*s.a) + ", i: " + name + "at }\n";
          block(s.then_block, depth + 1, out);
          out += pad(depth) + "}\n";
          break;
        }
        out += pad(depth) + "for (const " + js_name(s.name, in_rule_) + " of " + expr(*s.a, 0) + ") {\n";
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
        need_box("end_" + cur_kind_->name, nullptr);
        out += pad(depth) + "out_.end_" + cur_kind_->name + ".push(r)\n";
        break;
    }
  }

  void send_stmt(const Stmt& s, int depth, std::string& out) {
    const Type* type = project_.types->of_decl(TK::Struct, s.event);
    std::string desc = ty(type);
    bool to_state = s.a->ref == Ref::State;
    std::string queue = s.name + "_";
    std::string target = to_state ? "0" : expr(*s.a, 0);
    need_box(queue, s.event);
    std::string fields;
    for (const FieldInit& f : s.fields) {
      for (const Param& p : s.event->params) {
        if (p.name == f.name) fields += ", " + f.name + ": " + as(*f.value, p.resolved, 0);
      }
    }
    if (!to_state) {
      for (const Param& p : s.event->params) {
        if (p.name == "id") fields += ", id: " + target;
      }
    }
    out += pad(depth) + "out_." + queue + ".push([" + target + ", { ...M.zero(" + desc + ")" + fields + " }])\n";
  }

  void spawn_stmt(const Stmt& s, int depth, std::string& out) {
    Decl* kind = nullptr;
    for (DeclP& d : module_.decls) {
      if (d->kind == DK::Kind && d->name == s.name) kind = d.get();
    }
    if (kind == nullptr) throw Unsupported{"spawns a kind in another module"};
    need_box("spawn_" + kind->name, nullptr);
    spawned_.insert(kind->name);
    std::string text;
    for (DeclP& m : kind->members) {
      if (m->kind != DK::Key && m->kind != DK::In) continue;
      for (const FieldInit& f : s.fields) {
        if (f.name == m->name) text += (text.empty() ? "" : ", ") + m->name + ": " + as(*f.value, m->vtype, 0);
      }
    }
    out += pad(depth) + "out_.spawn_" + kind->name + ".push({ " + text + " })\n";
  }

  void need_box(const std::string& name, Decl* event) {
    uses_box_ = true;
    if (std::find(box_.begin(), box_.end(), name) != box_.end()) return;
    box_.push_back(name);
    if (event != nullptr) world.queues.push_back({event, name});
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
      indent_ = 0;
      std::string value = as(*d.value, d.vtype, 0);
      if (reached_.tune != nullptr && reached_.tune->retuned.count(&d) != 0) {
        // A play build reads it at run time. A fresh start puts the kept value in place, or works it out again.
        bool tunable = reached_.tune->tunable.count(&d) != 0;
        std::string key = module_.name + "." + d.name;
        w_.consts[&d] = "// const " + d.name + ". From " + source_line(d) + (tunable ? ". Tunable: `tune(" + js_string(key) + ", VALUE)`" : ". Worked out again when a tunable it reads changes") +
                        ".\nexport let " + name_of(d) + note(d.vtype) + " = " + value + "\n";
        w_.tune_values[&d] = name_of(d) + " = " + (tunable ? "tune$.pick(" + js_string(key) + ", " + value + ")" : value);
        return;
      }
      w_.consts[&d] = "// const " + d.name + ". From " + source_line(d) + ".\nexport const " + name_of(d) + note(d.vtype) + " = " + value + "\n";
    } catch (const Unsupported& u) {
      skip(d.span, "const " + d.name, u.reason);
    }
  }

  void piece_fn(Decl& d) {
    if (d.stub) return;
    if (d.shader) return skip(d.span, "shader " + d.name, "a shader is checked, but nothing lowers one yet");
    try {
      in_rule_ = false;
      current_ret_ = d.vtype;
      std::string params;
      for (size_t i = 0; i < d.params.size(); i += 1) params += (i > 0 ? ", " : "") + js_name(d.params[i].name, false) + note(d.params[i].resolved);
      std::string body;
      block(d.body, 1, body);
      fns_ += "// fn " + d.name + ". From " + source_line(d) + ".\nexport function " + name_of(d) + "(" + params + ")" + note(d.vtype) + " {\n" + body + "}\n\n";
    } catch (const Unsupported& u) {
      skip(d.span, "fn " + d.name, u.reason);
    }
  }

  void piece_type(Decl& d) {
    try {
      ty(project_.types->of_decl(d.kind == DK::TypeEnum ? TK::Enum : TK::Struct, &d));
    } catch (const Unsupported& u) {
      skip(d.span, "type " + d.name, u.reason);
    }
  }

  void piece_face(Decl& face) {
    std::string name = prefix() + face.name + "Face";
    std::string out = "// The rows of face " + face.name + " as they stood at the end of last tick. From " + source_line(face) + ".\nexport function " + name + "() {\n  return { ";
    try {
      for (DeclP& f : face.members) {
        ty(f->vtype);
        out += f->name + ": [] as any[], ";
      }
      if (Decl* key = face_key(face)) {
        ty(key->vtype);
        out += "key: [] as any[], ";
      }
      out += "count: 0 }\n}\n\n";
      if (!w_.typed) {
        size_t at;
        while ((at = out.find(" as any[]")) != std::string::npos) out.erase(at, 9);
      }
      fns_ += out;
    } catch (const Unsupported& u) {
      skip(face.span, "face " + face.name, u.reason);
    }
  }

  Decl* face_key(Decl& face) {
    for (DeclP& d : w_.home[&face]->decls) {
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

  std::string key_params(Decl& d) {
    std::string out;
    for (size_t i = 0; i < d.params.size(); i += 1) out += (i > 0 ? ", " : "") + js_name(d.params[i].name, false) + note(d.params[i].resolved);
    return out;
  }

  std::string key_fields(Decl& d) {
    std::string out;
    for (Param& p : d.params) out += p.name + ": " + js_name(p.name, false) + ", ";
    return out;
  }

  // A recipe is a function of its key, handing back its levels as calls.
  void piece_recipe(Decl& d) {
    try {
      in_recipe_ = true;
      std::string statics, inside, members;
      for (DeclP& m : d.members) {
        if (m->kind == DK::Identity) {
          indent_ = 1;
          inside += "  const identity = ()" + (w_.typed ? ": any" : std::string()) + " => " + expr(*m->value, 0) + "\n";
        }
      }
      for (DeclP& m : d.members) {
        if (m->kind == DK::Level && reached_.parts.count(&d) == 0) {
          indent_ = 1;
          members += "    " + m->name + ": ()" + any() + " => " + expr(*m->value, 0) + ",\n";
        }
      }
      if (has_parts(d)) statics = parts_text(d);
      in_recipe_ = false;
      std::string name = name_of(d);
      std::string out = statics + "// recipe " + d.name + ". From " + source_line(d) + ". A pure function of its key: identity, then levels, richest first.\nexport function " + name + "$recipe(" + key_params(d) + ") {\n";
      out += inside + "  return {\n    " + key_fields(d) + "\n    identity,\n" + members;
      if (has_parts(d)) out += "    parts: (select" + any() + " = M.select()) => M.finish(" + name + "$rows(identity()), select, true),\n";
      recipes_ += out + "  }\n}\n\n";
    } catch (const Unsupported& u) {
      in_recipe_ = false;
      skip(d.span, "recipe " + d.name, u.reason);
    }
  }

  std::string enum_text(const Type* t, const std::string& value) {
    std::string names;
    for (const std::string& n : t->decl->names) names += (names.empty() ? "" : ", ") + js_string(n);
    return "[" + names + "][" + value + "]";
  }

  std::string part_row(Decl& d, Decl& m, int declared, const std::string& pad_text) {
    std::string out = pad_text + "const p = M.part()\n";
    out += pad_text + "p.base = " + js_string(m.name) + "\n";
    out += pad_text + (m.key ? "p.index = i\n" + pad_text + "p.path = " + js_string(m.name + "[") + " + i + \"]\"\n" : "p.path = " + js_string(m.name) + "\n");
    std::string number = std::to_string(declared);
    for (FieldInit& f : m.fields) {
      if (f.name == "number" && f.value) number = expr(*f.value, 0);
    }
    out += pad_text + "p.number = Number(" + number + ") | 0\n";
    for (const std::string& tag : m.names) out += pad_text + "p.tags.push(" + js_string(tag) + ")\n";
    for (FieldInit& f : m.fields) {
      if (f.name == "number" || !f.value) continue;
      std::string value = expr(*f.value, 0);
      const Type* t = f.value->type;
      if (t->kind == TK::Text) {
      } else if (t->kind == TK::Enum) value = enum_text(t, value);
      else if (is_float(t)) value = "M.text_of_real(" + value + ")";
      else if (t->kind == TK::Bool) value = "(" + value + " ? \"1\" : \"0\")";
      else value = "String(" + value + ")";
      out += pad_text + "p.values.push([" + js_string(f.name) + ", " + value + "])\n";
    }
    if (m.target) {
      std::string path = format_expr(*m.target);
      bool named = false;
      for (DeclP& other : d.members) named = named || (other->kind == DK::Part && other->name == path);
      if (named) {
        out += pad_text + "p.parent_path = " + js_string(path) + "\n";
        for (DeclP& other : d.members) {
          if (other->kind != DK::Part || other->name != path) continue;
          for (FieldInit& f : other->fields) {
            if (f.name == "number" && f.value) out += pad_text + "p.parent = Number(" + expr(*f.value, 0) + ") | 0\n";
          }
        }
      } else {
        out += pad_text + "p.parent = Number(" + expr(*m.target, 0) + ") | 0\n";
      }
    }
    if (m.value) {
      out += pad_text + "p.make = () => " + name_of(d) + "$part_" + dotless(m.name) + "(identity_" + std::string(m.key ? ", it" : "") + ")\n";
    } else {
      uint64_t size = 0, digest = 0;
      file_facts(m, size, digest);
      out += pad_text + "p.kind = \"file\"\n" + pad_text + "p.size = " + std::to_string(size) + "\n" + pad_text + "p.digest = " + std::to_string(digest) + "n\n";
    }
    return out + pad_text + "out.push(p)\n";
  }

  void file_facts(const Decl& part, uint64_t& size, uint64_t& digest) {
    std::string name = part.label.substr(1, part.label.size() - 2);
    std::string source = project_.files[module_.file].path;
    size_t slash = source.rfind('/');
    std::string path = slash == std::string::npos ? name : source.substr(0, slash + 1) + name;
    bool ok = false;
    std::string bytes = read_file(path, &ok);
    if (!ok) {
      problems.push_back({Code::MOL0603, part.span, "can't open " + name});
      return;
    }
    if (import_facts(path, size, digest)) return;  // Imported: its class's outputs, as the C++ weighs them.
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char c : bytes) {
      h ^= c;
      h *= 0x100000001b3ull;
    }
    size = bytes.size();
    digest = h;
  }

  std::string parts_text(Decl& d) {
    std::string fns, rows, name = name_of(d);
    int declared = 0;
    in_part_ = true;
    for (DeclP& m : d.members) {
      if (m->kind != DK::Part) continue;
      int number = declared;
      declared += 1;
      if (!kept_part(d, *m)) continue;
      if (m->value) {
        indent_ = 0;
        std::string it = m->key ? ", it" + any() : "";
        fns += "function " + name + "$part_" + dotless(m->name) + "(identity_" + any() + it + ") {\n  return " + expr(*m->value, 0) + "\n}\n\n";
      }
      indent_ = 2;
      if (m->key) {
        rows += "  {\n    const list_ = " + expr(*m->key, 0) + "\n    for (let i = 0; i < list_.length; i += 1) {\n      const it = list_[i]\n";
        rows += part_row(d, *m, number, "      ") + "    }\n  }\n";
      } else {
        rows += "  {\n" + part_row(d, *m, number, "    ") + "  }\n";
      }
    }
    in_part_ = false;
    return fns + "// Every part, with its art not built yet. Identity always runs, so a part alone is the same bits.\nexport function " + name + "$rows(identity_" + any() + ") {\n  const out" + any() + " = []\n" + rows + "  return out\n}\n\n";
  }

  void piece_entry(Decl& d) {
    Decl& recipe = *d.entry_recipe;
    int number = entries_++;
    std::string name = prefix() + "show_" + std::to_string(number);
    try {
      if (d.entry_tail == "anim" || d.entry_tail == "sound") throw Unsupported{"`." + d.entry_tail + "` is reserved, and nothing in this slice has one"};
      std::string type = name_of(recipe);
      std::string open, body, args, close;
      int depth = 1;
      for (size_t i = 0; i < recipe.params.size(); i += 1) {
        Param& p = recipe.params[i];
        std::string pname = js_name(p.name, false);
        args += (i > 0 ? ", " : "");
        if (d.entry_each[i]) {
          body += pad(depth) + "for (let " + pname + " = 0; " + pname + " < " + std::to_string(p.resolved->decl->names.size()) + "; " + pname + " += 1) {\n";
          close = pad(depth) + "}\n" + close;
          depth += 1;
          args += pname;
        } else if (d.entry_args[i] != nullptr) {
          args += as(*d.entry_args[i], p.resolved, 0);
        } else if (p.fallback) {
          args += as(*p.fallback, p.resolved, 0);
        } else {
          open += (open.empty() ? "" : ", ") + pname + note(p.resolved);
          args += pname;
        }
      }
      if (d.entry_tail == "rule" || (d.entry_tail == "var" && d.entry_tail_name != "health")) return;
      std::string select = "  const s = M.select()\n";
      if (!d.entry_path.empty()) {
        select += "  s.path = " + js_string(d.entry_path[0]) + "\n";
        if (d.entry_tag) select += "  s.tag = true\n";
        if (d.entry_path.size() > 1) select += "  s.value_name = " + js_string(d.entry_path[1]) + "\n  s.value = " + js_string(d.entry_path[2]) + "\n";
      }
      if (d.entry_index != nullptr) select += "  s.index = Number(" + expr(*d.entry_index, 0) + ") | 0\n";
      if (d.entry_tail == "var" && d.entry_tail_name == "health") {
        entries_text_ += "// " + format_header(d) + "\nexport function " + name + "(" + open + ") {\n" + select + "  const r = " + type + "$recipe(" + args + ")\n  return M.finish(" + type + "$rows(r.identity()), s, false)\n}\n\n";
        return;
      }
      entries_text_ += "// " + format_header(d) + "\nexport function " + name + "(" + open + ") {\n" + select + "  const out" + any() + " = []\n";
      entries_text_ += body + pad(depth) + "out.push(..." + type + "$recipe(" + args + ").parts(s))\n" + close + "  return out\n}\n\n";
    } catch (const Unsupported& u) {
      skip(d.span, "show line", u.reason);
    }
  }

  void piece_space(Decl& d) {
    try {
      std::string out = "// space " + d.name + ". From " + source_line(d) + ". The engine picks the cells, and only those near what's looking exist.\nexport function " + name_of(d) + "$space(" + key_params(d) + ") {\n  return {\n    " + key_fields(d) + "\n";
      for (DeclP& m : d.members) {
        if (m->kind == DK::Keep) {
          for (const KeepLimit& limit : m->keeps) out += "    keep_" + limit.target + ": " + limit.count + ",\n";
        }
      }
      for (DeclP& m : d.members) {
        indent_ = 2;
        if (m->kind == DK::Cells) out += "    cells: ()" + any() + " => " + expr(*m->value, 0) + ",\n";
        if (m->kind == DK::Level) out += "    " + m->name + ": ()" + any() + " => " + expr(*m->value, 0) + ",\n";
        if (m->kind == DK::Item) {
          std::string params;
          for (size_t i = 0; i < m->params.size(); i += 1) params += (i > 0 ? ", " : "") + js_name(m->params[i].name, false) + note(m->params[i].resolved);
          out += "    " + m->name + ": (" + params + ")" + any() + " => " + expr(*m->value, 0) + ",\n";
        }
      }
      recipes_ += out + "  }\n}\n\n";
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
      if (m->kind == DK::On && !m->aside) piece_on(kind, *m, table);
      if (m->kind == DK::Home) piece_home(kind, *m, table);
      if (m->kind == DK::SpawnEach) piece_spawn_each(kind, *m, table);
    }
    if (!only) {
      piece_columns(kind, table);
      piece_draws(kind, table);
      piece_spawn(kind, table);
      if (std::find(table_order_.begin(), table_order_.end(), table) == table_order_.end()) table_order_.push_back(table);
      piece_lets(kind, table);
    }
    piece_always_lines(kind, table, only);
  }

  void piece_home(Decl& kind, Decl& m, const std::string& table) {
    std::string id = kind.name + "." + m.name;
    cur_kind_ = &kind;
    try {
      start_row();
      Decl* stub = m.home_stub;
      if (stub == nullptr) throw Unsupported{"no `Home." + m.name + "` is declared"};
      std::string params;
      for (const Param& p : m.params) params += ", " + js_name(p.name, true) + note(p.resolved);
      indent_ = 1;
      std::string value = as(*m.value, stub->vtype, 0);
      rules_ += "// home " + m.name + ". From " + source_line(m) + ", " + id + ".\nexport function " + prefix() + "home_" + kind.name + "_" + m.name + "(t" + any() + row_params() + ", r" + any() + params + ") {\n" + prelude_ + "  return " + value + "\n}\n\n";
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(m.span, id, u.reason);
    }
    in_rule_ = false;
  }

  void piece_spawn_each(Decl& kind, Decl& m, const std::string& table) {
    std::string id = kind.name + ": " + piece_header(m);
    cur_kind_ = &kind;
    try {
      start_row();
      std::string done = column("spawned_" + m.name, project_.types->bool_type());
      Stmt one;
      one.kind = SK::Spawn;
      one.name = m.name;
      one.span = m.span;
      one.fields = std::move(m.fields);
      indent_ = 3;
      std::string list = expr(*m.value, 0);
      std::string body = pad(2) + "for (const " + js_name("it", true) + " of " + list + ") {\n";
      spawn_stmt(one, 3, body);
      body += pad(2) + "}\n" + pad(2) + done + " = true\n";
      m.fields = std::move(one.fields);
      std::string name = prefix() + "spawn_each_" + kind.name + "_" + m.name;
      world.rules.push_back(name + "(w." + world_name() + table + world_args() + ")");
      rules_ += "// spawn " + m.name + " each. From " + source_line(m) + ".\nexport function " + name + "(t" + any() + row_params() + ") {\n  for (let r = 0; r < t.count; r += 1) {\n" + prelude_ + pad(2) + "if (" + done + ") continue\n" + body + "  }\n}\n\n";
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(m.span, id, u.reason);
    }
    in_rule_ = false;
  }

  void piece_always_lines(Decl& kind, const std::string& table, bool only) {
    cur_kind_ = &kind;
    start_row();
    std::string body;
    for (DeclP& m : kind.members) {
      if (m->kind != DK::Always || (only && !kept(*m))) continue;
      std::string id = kind.name + ": " + piece_header(*m);
      try {
        indent_ = 2;
        std::string held = expr(*m->value, 0);
        body += pad(2) + "report.check(" + held + ", " + js_string(source_line(*m) + " always " + format_expr(*m->value)) + ", r)\n";
      } catch (const Unsupported& u) {
        skip(m->span, id, u.reason);
      }
    }
    if (!body.empty()) {
      rules_ += "// The always lines of " + kind.name + ", one row at a time. A replay runs this each tick.\nexport function " + prefix() + "always_" + kind.name + "(t" + any() + ", report" + any() + row_params() + ") {\n  for (let r = 0; r < t.count; r += 1) {\n" + prelude_ + body + "  }\n}\n\n";
      world.always.push_back("report_.table = " + js_string(kind.name) + "\n  " + prefix() + "always_" + kind.name + "(w." + world_name() + table + ", report_" + world_args() + ")");
      finish_row(table);
    }
    in_rule_ = false;
  }

  void piece_columns(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    start_row();
    Table t;
    t.name = kind.name;
    t.module = module_.name;
    t.member = world_name() + table;
    for (DeclP& m : kind.members) {
      if (m->kind != DK::Key && m->kind != DK::In && m->kind != DK::Var) continue;
      try {
        column(m->name, m->vtype);
        // C++ shows a column under its name with any `_` that keeps it clear of a keyword dropped, which is the source's name.
        t.columns.push_back({m->name, m->name, ty(m->vtype)});
      } catch (const Unsupported& u) {
        skip(m->span, kind.name + "." + m->name, u.reason);
      }
    }
    finish_row(table);
    in_rule_ = false;
    world.tables.push_back(std::move(t));
  }

  void piece_lets(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    start_row();
    std::string body;
    for (DeclP& m : kind.members) {
      if (m->kind != DK::Let) continue;
      try {
        indent_ = 2;
        std::string value = let_read(*m);
        std::string type = "M.i64";
        if (m->vtype->kind == TK::Query) value += ".length";
        else type = ty(m->vtype);
        body += pad(2) + "v.let(" + js_string(m->name) + ", " + value + ", " + type + ")\n";
      } catch (const Unsupported&) {
        body += pad(2) + "// let " + m->name + " can't be read here.\n";
      }
    }
    if (body.find("v.let") != std::string::npos) {
      rules_ += "// Each let of " + kind.name + ", by row.\nexport function " + prefix() + "lets_" + kind.name + "(t" + any() + row_params() + ", v" + any() + ") {\n  for (let r = 0; r < t.count; r += 1) {\n    v.row(r)\n" + prelude_ + body + "  }\n}\n\n";
      for (Table& t : world.tables) {
        if (t.name == kind.name) t.lets = prefix() + "lets_" + kind.name + "(w." + world_name() + table + world_args() + ", v)";
      }
      finish_row(table);
    }
    in_rule_ = false;
  }

  std::string draw_line(const Decl& m) {
    const Expr& e = *m.value;
    std::string at = m.at ? as(*m.at, project_.types->vec3(), 0) : "{ x: 0, y: 0, z: 0 }";
    if (e.ref == Ref::Stub) return m.at ? "M.drawn_at = " + at + "; " + expr(e, 0) + "; M.drawn_at = { x: 0, y: 0, z: 0 }" : expr(e, 0);
    if (e.ref == Ref::Space) return "host.draw_space(" + name_of(*e.decl) + "$space(" + call_args(e) + "), " + at + ")";
    if (e.ref == Ref::Recipe) return "host.draw_recipe(" + name_of(*e.decl) + "$recipe(" + call_args(e) + "), " + at + ")";
    throw Unsupported{"this draw isn't an engine call yet"};
  }

  void piece_draws(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    start_row();
    std::string body;
    for (DeclP& m : kind.members) {
      if (m->kind != DK::Draw && m->kind != DK::Show) continue;
      try {
        indent_ = 2;
        std::string cond = m->cond ? test(*m->cond, 0) : "";
        std::string line = draw_line(*m);
        body += pad(2) + (cond.empty() ? line : "if (" + cond + ") { " + line + " }") + "\n";
      } catch (const Unsupported& u) {
        skip(m->span, kind.name + ": " + piece_header(*m), u.reason);
      }
    }
    if (!body.empty()) {
      rules_ += "// What " + kind.name + " draws and shows.\nexport function " + prefix() + "draw_" + kind.name + "(t" + any() + row_params() + ") {\n  for (let r = 0; r < t.count; r += 1) {\n" + prelude_ + body + "  }\n}\n\n";
      world.draws.push_back(prefix() + "draw_" + kind.name + "(w." + world_name() + table + world_args() + ")");
      finish_row(table);
    }
    in_rule_ = false;
  }

  void piece_screen(Decl& screen) {
    if (world.ui) return piece_screen_ui(screen);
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
      std::string guard = screen.cond ? pad(1) + "if (!(" + test(*screen.cond, 0) + ")) return\n" : "";
      rules_ += "// What the screen " + screen.name + " shows. From " + source_line(screen) + ".\nexport function " + prefix() + "screen_" + screen.name + "(t" + any() + row_params() + ") {\n  const r = 0\n" + prelude_ + guard + body + "}\n\n";
      world.draws.push_back(prefix() + "screen_" + screen.name + "(w." + world_name() + table + world_args() + ")");
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(screen.span, "screen " + screen.name, u.reason);
    }
    in_rule_ = false;
  }

  // The game's theme, as lines setting the layer's theme `t` (M17). molten_ui.hpp's twin.
  void piece_theme(Decl& theme) {
    for (DeclP& m : theme.members) {
      if (m->kind == DK::Style && ui_key(m->name) >= 0) world.ui_theme += "  t[" + std::to_string(ui_key(m->name)) + "] = " + format_expr(*m->value) + "  // " + m->name + "\n";
    }
    world.ui_kit = ui_kit_call_ts(theme);
  }

  // A screen on the UI layer: the C++ lowering's piece_screen_ui, line for line, so both build the same ScreenDoc.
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
        at = "Number((" + v + ").x), Number((" + v + ").y), Number((" + v + ").z)";
      }
      std::string width = screen.width ? "Number(" + expr(*screen.width, 0) + ")" : "0";
      std::string open = pad(1) + "ui.screen(" + js_string(screen.name) + ", " + std::to_string(target) + ", " + std::to_string(ui_anchor(screen.ui_anchor)) + ", " + js_string(unquoted(screen.ui_panel)) +
                         ", " + at + ", " + width + ", " + (screen.size_w.empty() ? "0" : screen.size_w) + ", " + (screen.size_h.empty() ? "0" : screen.size_h) + ")\n";
      std::string body = ui_lines(screen, js_string(screen.name), 1);
      std::string guard = screen.cond ? pad(1) + "if (!(" + test(*screen.cond, 0) + ")) return\n" : "";
      rules_ += "// The screen " + screen.name + " on the UI layer. From " + source_line(screen) + ".\nexport function " + prefix() + "ui_screen_" + screen.name + "(t" + any() + row_params() + ", ui" + any() +
                ") {\n  const r = 0\n" + prelude_ + guard + open + body + pad(1) + "ui.end_screen()\n}\n\n";
      world.ui_draws.push_back(prefix() + "ui_screen_" + screen.name + "(w." + world_name() + table + world_args() + ", ui)");
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(screen.span, "screen " + screen.name, u.reason);
    }
    in_rule_ = false;
  }

  std::pair<std::string, std::string> ui_action(Decl& m) {
    if (m.target || m.value->kind != EK::Call || m.value->kids[0]->kind != EK::Field || m.ui_action == nullptr) throw Unsupported{"a button calls a state's action: `button \"Buy\" = game.buy(1)`"};
    std::string json, text = "{";
    for (size_t i = 1; i < m.value->kids.size(); i += 1) {
      text += std::string(i > 1 ? "," : "") + "\"" + m.ui_action->params[i - 1].name + "\":";
      json += (json.empty() ? "" : " + ") + js_string(text) + " + M.ui.number(Number(" + expr(*m.value->kids[i], 0) + "))";
      text.clear();
    }
    json = json.empty() ? "\"{}\"" : json + " + \"}\"";
    return {js_string(format_expr(*m.value->kids[0])), json};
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
          line = pad(depth) + "ui.text(M.ui.T." + type + ", " + me + ", M.shown(" + expr(*m->value, 0) + "))\n";
          break;
        case DK::Column:
          line = pad(depth) + "ui.text(M.ui.T.CELL, " + me + ", M.shown(" + expr(*m->value, 0) + "), " + js_string(unquoted(m->label)) + ")\n";
          break;
        case DK::Style:
          line = pad(depth) + "ui.style(" + std::to_string(ui_key(m->name)) + ", " + format_expr(*m->value) + ")\n";
          break;
        case DK::UiOn: {
          auto [action, value] = ui_action(*m);
          line = pad(depth) + "ui.on(" + std::to_string(ui_input(m->name)) + ", " + action + ", " + value + ")\n";
          break;
        }
        case DK::Button: {
          auto [action, value] = ui_action(*m);
          std::string off = m->off ? test(*m->off, 0) : "false";
          line = pad(depth) + "ui.button(M.ui.T.BUTTON, " + me + ", " + js_string(unquoted(m->label)) + ", !(" + off + "), " + (m->back ? "true" : "false") + ", " + action + ", " + value + ")\n";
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
            std::string row_id = "(" + me + " + \"[\" + M.shown(" + expr(*each->key, 0) + ") + \"]\")";
            rows = pad(inner + 1) + "for (const " + js_name(each->bind, in_rule_) + " of " + expr(*each->value, 0) + ") {\n";
            std::string cells = ui_lines(*m, row_id, inner + 2);
            rows += pad(inner + 2) + "ui.open(M.ui.T.ROW, " + row_id + ")\n" + cells + pad(inner + 2) + "ui.close()\n" + pad(inner + 1) + "}\n";
          } else {
            rows = ui_lines(*m, me, inner + 1);
          }
          line = pad(inner) + "ui.open(M.ui.T." + type + ", " + me + ")\n" + rows + pad(inner) + "ui.close()\n";
          if (m->cond) line = pad(depth) + "if (" + test(*m->cond, 0) + ") {\n" + line + pad(depth) + "}\n";
          indent_ = depth;
          break;
        }
        case DK::Widget: {
          const std::string& w = m->name;
          if (w == "bar") {
            line = pad(depth) + "ui.bar(" + me + ", " + js_string(unquoted(m->label)) + ", Number(" + expr(*m->value, 0) + "), Number(" + expr(*m->target, 0) + "))\n";
          } else if (w == "slot") {
            auto [action, value] = ui_action(*m);
            std::string off = m->off ? test(*m->off, 0) : "false";
            line = pad(depth) + "ui.button(M.ui.T.SLOT, " + me + ", " + js_string(unquoted(m->label)) + ", !(" + off + "), " + (m->back ? "true" : "false") + ", " + action + ", " + value + ")\n";
          } else if (w == "subtitle" || w == "tooltip") {
            line = pad(depth) + "ui.text(M.ui.T." + type + ", " + me + ", M.shown(" + expr(*m->value, 0) + "))\n";
          } else if (w == "chat") {
            line = pad(depth) + "ui.open(M.ui.T.CHAT, " + me + ", " + (m->count.empty() ? "0" : m->count) + ")\n" + pad(depth) + "for (const line_ of " + expr(*m->value, 0) + ") ui.text(M.ui.T.LINE, " + me + " + \".line\", M.shown(line_))\n" + pad(depth) + "ui.close()\n";
          } else {
            int inner = depth + (m->cond ? 1 : 0);
            std::string kids = ui_lines(*m, me, inner + 1);
            line = pad(inner) + "ui.open(M.ui.T." + type + ", " + me + ", " + (m->count.empty() ? "0" : m->count) + ")\n" + kids + pad(inner) + "ui.close()\n";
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

  static std::string unquoted(const std::string& s) { return s.size() >= 2 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s; }
  std::string screen_call(const char* name, const std::string& args) { return "host[\"ui." + std::string(name) + "\"](" + args + ")\n"; }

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
        case DK::Column: out += pad(depth) + screen_call("cell", js_string(unquoted(m->label)) + ", M.shown(" + expr(*m->value, 0) + ")"); break;
        case DK::Button: {
          if (m->target || m->value->kind != EK::Call || m->value->kids[0]->kind != EK::Field) throw Unsupported{"a button calls a state's action: `button \"Buy\" = game.buy(1)`"};
          std::string args = "[";
          for (size_t i = 1; i < m->value->kids.size(); i += 1) args += (i > 1 ? ", " : "") + std::string("Number(") + expr(*m->value->kids[i], 0) + ")";
          std::string off = m->off ? test(*m->off, 0) : "false";
          out += pad(depth) + screen_call("button", js_string(unquoted(m->label)) + ", !(" + off + "), " + js_string(format_expr(*m->value->kids[0])) + ", " + args + "]");
          if (holder.kind == DK::Screen) out += pad(depth) + screen_call("row", "");
          break;
        }
        case DK::Table:
        case DK::List: {
          std::string inner, head;
          for (DeclP& k : m->members) {
            if (k->kind != DK::Each) continue;
            head = "for (const " + js_name(k->bind, in_rule_) + " of " + expr(*k->value, 0) + ") {\n";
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

  static bool has_column(const std::vector<std::string>& columns, const std::string& name) { return std::find(columns.begin(), columns.end(), name) != columns.end(); }

  void piece_spawn(Decl& kind, const std::string& table) {
    cur_kind_ = &kind;
    std::string id = "spawn " + kind.name;
    bool state = kind.kind == DK::State;
    try {
      std::string fields;
      for (DeclP& m : kind.members) {
        if (m->kind == DK::Key || m->kind == DK::In) fields += "[" + js_string(m->name) + ", " + ty(m->vtype) + "], ";
        if (kind.behaviour && m->kind == DK::Var) fields += "[" + js_string(m->name) + ", " + ty(m->vtype) + "], [" + js_string("mol_override_" + m->name) + ", M.bool], ";
      }
      std::string body;
      for (int pass = 0; pass < 8; pass += 1) {
        start_row();
        auto& columns = tables_[table];
        size_t before = columns.size();
        std::string inputs, arts, vars;
        for (DeclP& m : kind.members) {
          const std::string& name = m->name;
          if ((m->kind == DK::Key || m->kind == DK::In) && has_column(columns, name)) inputs += "  t." + name + ".push(n." + name + ")\n";
          if (m->kind == DK::Art) {
            std::string made;
            for (const std::string& c : std::vector<std::string>(columns)) {
              bool whole = c == name;
              bool field = c.rfind(name + "_", 0) == 0 && art_fields_.count(c) != 0;
              if (!whole && !field) continue;
              if (made.empty()) {
                if (m->value->type == nullptr || m->value->type->kind != TK::Recipe) throw Unsupported{"art `" + m->name + "` isn't from a recipe"};
                indent_ = 1;
                made = name + "_art_";
                arts += "  const " + made + " = " + name_of(*m->value->type->decl) + "$recipe(" + call_args(*m->value) + ").identity()\n";
              }
              arts += "  t." + c + ".push(" + made + (whole ? "" : art_fields_[c]) + ")\n";
            }
          }
          if (m->kind == DK::SpawnEach && has_column(columns, "spawned_" + m->name)) inputs += "  t.spawned_" + m->name + ".push(false)\n";
          if (m->kind == DK::Var && has_column(columns, name)) {
            indent_ = 1;
            std::string initial = as(*m->value, m->vtype, 0);
            if (kind.behaviour) initial = "n.mol_override_" + m->name + " ? n." + name + " : " + initial;
            vars += "  t." + name + ".push(" + initial + ")\n";
          }
        }
        if (!rule_faces_.empty() || uses_tick_) throw Unsupported{"a start value reads the running game"};
        finish_row(table);
        body = inputs + arts + prelude_ + vars;
        if (tables_[table].size() == before) break;
      }
      if (!state) w_.descriptors += "export const " + prefix() + kind.name + "New$T = M.struct([" + fields + "])\n";
      spawns_ += "// Starts a row of " + kind.name + ".\nexport function " + prefix() + "spawn_" + kind.name + "(t" + any() + (state ? "" : ", n" + any()) + ") {\n  const r = t.count\n" + body + "  t.count += 1\n}\n\n";
      if (!state) (kind.behaviour ? world.attachments : world.spawns).push_back({kind.name, "const n = M.from_json(" + prefix() + kind.name + "New$T, j, M.zero(" + prefix() + kind.name + "New$T))\n    " + prefix() + "spawn_" + kind.name + "(w." + world_name() + table + ", n)"});
      if (state) world.start.push_back(prefix() + "spawn_" + kind.name + "(w." + world_name() + table + ")");
    } catch (const Unsupported& u) {
      if (state || kind.behaviour || spawned_.count(kind.name) != 0) skip(kind.span, id, u.reason);
    }
    in_rule_ = false;
  }

  void piece_apply(Decl& kind, const std::string& table) {
    bool ends = std::find(box_.begin(), box_.end(), "end_" + kind.name) != box_.end();
    bool spawns = std::find(box_.begin(), box_.end(), "spawn_" + kind.name) != box_.end();
    if (!ends && !spawns) return;
    std::string out = "// Who ended and who started this tick, in " + kind.name + ".\nexport function " + prefix() + "apply_" + kind.name + "(t" + any() + ", out_" + any() + ") {\n";
    if (ends) {
      out += "  M.settle_ends(out_.end_" + kind.name + ")\n";
      for (const std::string& c : tables_[table]) out += "  M.erase_rows(t." + c + ", out_.end_" + kind.name + ")\n";
      out += "  t.count -= out_.end_" + kind.name + ".length\n  out_.end_" + kind.name + ".length = 0\n";
    }
    if (spawns) out += "  for (const n of out_.spawn_" + kind.name + ") " + prefix() + "spawn_" + kind.name + "(t, n)\n  out_.spawn_" + kind.name + ".length = 0\n";
    spawns_ += out + "}\n\n";
    world.apply.push_back(prefix() + "apply_" + kind.name + "(w." + world_name() + table + ", w." + world_name() + "out)");
  }

  void piece_state(Decl& state) {
    std::string table = state.name + "s";
    cur_kind_ = &state;
    for (DeclP& m : state.members) {
      if (m->kind == DK::On && !m->aside) piece_on(state, *m, table);
      if (m->kind == DK::Action) piece_action(state, *m, table);
      if (m->kind == DK::Pause) piece_pause(state, *m, table);
      if (m->kind == DK::Rule) piece_rule(state, *m, table);
    }
    piece_columns(state, table);
    for (DeclP& m : state.members) {
      if (m->kind != DK::Var || m->save.empty()) continue;
      std::string store = m->save.substr(1, m->save.size() - 2);
      if (!w_.save_store.empty() && w_.save_store != store) {
        skip(m->span, state.name + "." + m->name, "a module saves to one name so far");
        continue;
      }
      w_.save_store = store;
      try {
        world.saves.push_back({store, m->name, world_name() + table, ty(m->vtype)});
      } catch (const Unsupported& u) {
        skip(m->span, state.name + "." + m->name, u.reason);
      }
    }
    piece_spawn(state, table);
    if (std::find(table_order_.begin(), table_order_.end(), table) == table_order_.end()) table_order_.push_back(table);
    piece_lets(state, table);
  }

  void piece_action(Decl& state, Decl& action, const std::string& table) {
    std::string id = state.name + ".action " + action.name;
    try {
      start_row();
      cur_kind_ = &state;
      std::string params = "t" + any();
      for (Param& p : action.params) params += ", " + js_name(p.name, true) + note(p.resolved);
      std::string body;
      block(action.body, 1, body);
      params += row_params();
      std::string fn = prefix() + "action_" + state.name + "_" + action.name;
      rules_ += "// action " + action.name + ". From " + source_line(action) + ": the host calls this.\nexport function " + fn + "(" + params + ") {\n  const r = 0\n" + prelude_ + body + "}\n\n";
      std::string call, args;
      for (Param& p : action.params) {
        std::string type = ty(p.resolved);
        call += "const " + js_name(p.name, true) + " = M.from_json(" + type + ", j?.[" + js_string(p.name) + "], M.zero(" + type + "))\n    ";
        args += ", " + js_name(p.name, true);
      }
      world.actions.push_back({state.name + "." + action.name, call + fn + "(w." + world_name() + table + args + world_args() + ")"});
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(action.span, id, u.reason);
    }
    in_rule_ = false;
  }

  void piece_pause(Decl& state, Decl& pause, const std::string& table) {
    try {
      start_row();
      cur_kind_ = &state;
      indent_ = 1;
      std::string cond = test(*pause.cond, 0);
      rules_ += "// Whether the sim stands still. From " + source_line(pause) + ".\nexport function " + prefix() + "paused_" + state.name + "(t" + any() + row_params() + ") {\n  const r = 0\n" + prelude_ + "  return " + cond + "\n}\n\n";
      world.pauses.push_back(prefix() + "paused_" + state.name + "(w." + world_name() + table + world_args() + ")");
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(pause.span, state.name + ".pause", u.reason);
    }
    in_rule_ = false;
  }

  void fill_world() {
    for (const std::string& table : table_order_) {
      std::string columns;
      for (const std::string& c : tables_[table]) columns += c + ": [], ";
      world.members.push_back(world_name() + table + ": { " + columns + "count: 0 },");
    }
    if (!box_.empty()) {
      std::string lists;
      for (const std::string& line : box_) lists += line + ": [], ";
      world.box = world_name();
      world.box_name = world_name();
      world.members.push_back(world_name() + "in: { " + lists + "} as any,");
      world.members.push_back(world_name() + "out: { " + lists + "} as any,");
    }
    for (const std::string& f : face_members_) world.members.push_back(f);
  }

  void piece_on(Decl& kind, Decl& on, const std::string& table) {
    std::string id = kind.name + ".on " + on.name;
    cur_kind_ = &kind;
    try {
      start_row();
      const Type* event_type = on.params[0].resolved;
      std::string desc = ty(event_type);
      std::string body;
      block(on.body, 1, body);
      std::string params = "t" + any() + ", r" + any() + ", " + js_name(on.params[0].name, true) + any() + row_params();
      std::string fn = prefix() + "on_" + kind.name + "_" + on.name;
      rules_ += "// on " + on.name + ". From " + source_line(on) + ", " + id + ".\nexport function " + fn + "(" + params + ") {\n" + prelude_ + body + "}\n\n";
      std::string keys;
      const Type* key_type = nullptr;
      for (DeclP& m : kind.members) {
        if (m->kind == DK::Key) {
          column(m->name, m->vtype);
          keys = "w." + world_name() + table + "." + m->name;
          key_type = m->vtype;
        }
      }
      std::string call = fn + "(w." + world_name() + table + ", " + (keys.empty() ? "0" : "r_") + ", e_" + world_args() + ")";
      world.ons.push_back({event_type->decl, keys, call});
      bool has_id = false;
      for (const Param& p : event_type->decl->params) has_id = has_id || p.name == "id";
      std::string text = "let e_ = M.from_json(" + desc + ", j.value, M.zero(" + desc + "))\n    ";
      if (keys.empty()) {
        text += call;
        if (on.name == "begin") world.begin.push_back("{\n    const e_ = M.set_seed(" + desc + ", M.zero(" + desc + "), seed)\n    " + call + "\n  }");
      } else {
        std::string key = ty(key_type);
        text += "const to_ = M.from_json(" + key + ", j.to, M.zero(" + key + "))\n    ";
        if (has_id) text += "e_ = { ...e_, id: to_ }\n    ";
        text += "M.deliver([[to_, e_]], " + keys + ", (r_" + any() + ", e_" + any() + ") => { " + call + " })";
      }
      world.sends.push_back({on.name, text});
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(on.span, id, u.reason);
    }
    in_rule_ = false;
  }

  std::string row_params() {
    std::string out;
    for (Decl* face : rule_faces_) out += ", " + face_param(*face) + any();
    for (Decl* state : rule_states_) out += ", state_" + state->name + any();
    if (uses_tick_) out += ", tick" + any();
    if (uses_box_) out += ", out_" + any();
    return out;
  }

  std::string world_args() {
    std::string out;
    for (Decl* face : rule_faces_) out += ", w." + dotless(w_.home[face]->name) + "_" + face->name + "Face";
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
    for (const std::string& c : rule_columns_) {
      if (std::find(columns.begin(), columns.end(), c) == columns.end()) columns.push_back(c);
    }
    if (std::find(table_order_.begin(), table_order_.end(), table) == table_order_.end()) table_order_.push_back(table);
  }

  void piece_join(Decl& kind, Decl& join, const std::string& table) {
    std::string id = kind.name + ": " + piece_header(join);
    try {
      start_row();
      Decl* face = join.join_face;
      if (face == nullptr || w_.home[face] != &module_) throw Unsupported{"the face is in another module"};
      std::string body;
      indent_ = 2;
      for (FieldInit& f : join.fields) {
        std::string value = f.value ? expr(*f.value, 0) : column(f.name, field_type(*face, f.name));
        body += pad(2) + "out." + f.name + ".push(" + value + ")\n";
      }
      if (Decl* key = face_key(*face)) body += pad(2) + "out.key.push(" + column(key->name, key->vtype) + ")\n";
      if (uses_tick_) throw Unsupported{"a join can't read the tick yet"};
      std::string fn = prefix() + "snapshot_" + join.name;
      std::string text = "// join " + join.name + ". From " + source_line(join) + ". Taken at the end of a tick, so reads can't depend on rule order.\n";
      text += "export function " + fn + "(t" + any() + ") {\n  const out = " + prefix() + join.name + "Face()\n";
      text += "  for (let r = 0; r < t.count; r += 1) {\n" + prelude_ + body + "  }\n  out.count = t.count\n  return out\n}\n\n";
      rules_ += text;
      finish_row(table);
      face_members_.push_back(world_name() + face->name + "Face: " + prefix() + face->name + "Face(),");
      world.faces.push_back("w." + world_name() + face->name + "Face = " + fn + "(w." + world_name() + table + ")");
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

  bool uses_samples(const Expr& e) {
    if (e.kind == EK::Name && e.ref == Ref::Builtin && (e.text == "any" || e.text == "unit")) return true;
    for (const ExprP& kid : e.kids) {
      if (uses_samples(*kid)) return true;
    }
    return false;
  }

  void piece_always(Decl& d) {
    std::string id = "always " + format_expr(*d.value);
    try {
      indent_ = 2;
      std::string held = expr(*d.value, 0);
      std::string name = prefix() + "always_" + std::to_string(checks_.size() + 1);
      std::string text = source_line(d) + " " + id;
      std::string out = "// " + id + ". From " + source_line(d) + ".\nfunction " + name + "(report" + any() + ", samples" + any() + ") {\n  const sample = new M.Sample(" + std::to_string(d.span.line) + ")\n";
      out += "  for (let i = 0n; i < " + std::string(uses_samples(*d.value) ? "samples" : "1n") + "; i += 1n) {\n";
      out += pad(2) + "report.check(" + held + ", " + js_string(text) + ", i)\n  }\n}\n\n";
      checks_.push_back({name, out});
    } catch (const Unsupported& u) {
      skip(d.span, id, u.reason);
    }
  }

  std::string case_value(const VectorValue& v, const Type* t, const std::string& where) {
    auto bad = [&](const std::string& why) { throw BadVector{where + ": " + why}; };
    if (t->kind == TK::Float) {
      if (v.kind != VectorValue::Text || !hex_bits(v.text)) bad("a real number is its bits, as a \"0x...\" string of 16 digits");
      if (t->rank == 1) bad("f32 vectors aren't supported yet");
      return "M.bits(\"" + v.text + "\")";
    }
    if (t->kind == TK::Int) {
      if (v.kind != VectorValue::Number) bad("an integer is a plain number");
      return wide(t) ? v.text + "n" : v.text;
    }
    if (t->kind == TK::Bool) {
      if (v.kind != VectorValue::Bool) bad("expected true or false");
      return v.text;
    }
    if (t->kind == TK::Vec3) {
      if (v.kind != VectorValue::List || v.items.size() != 3) bad("a Vec3 is a list of three");
      return "{ x: " + case_value(v.items[0], project_.types->f64(), where) + ", y: " + case_value(v.items[1], project_.types->f64(), where) + ", z: " + case_value(v.items[2], project_.types->f64(), where) + " }";
    }
    throw Unsupported{"a vector can't hold " + t->name + " yet"};
  }

  void piece_vector(Decl& d) {
    std::string id = "vector " + d.name;
    std::string path = d.label.size() >= 2 ? d.label.substr(1, d.label.size() - 2) : d.label;
    std::string source = project_.files[module_.file].path;
    size_t slash = source.rfind('/');
    std::string file = (slash == std::string::npos ? "" : source.substr(0, slash + 1)) + path;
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
          args += (i > 0 ? ", " : "") + std::string("c[") + std::to_string(i) + "]";
        }
        for (DeclP& m : recipe->members) {
          if (m->kind == DK::Level && m->name == v.text) out_type = m->value->type;
        }
        call = name_of(*recipe) + "$recipe(" + args + ")." + v.text + "()";
      } else {
        Decl* fn = nullptr;
        for (DeclP& m : module_.decls) {
          if ((m->kind == DK::Fn || m->kind == DK::Const) && m->name == v.text) fn = m.get();
        }
        if (fn == nullptr) throw Unsupported{"it names something this module doesn't lower"};
        std::string args;
        for (size_t i = 0; i < fn->params.size(); i += 1) {
          params.push_back(&fn->params[i]);
          args += (i > 0 ? ", " : "") + std::string("c[") + std::to_string(i) + "]";
        }
        out_type = fn->vtype;
        call = name_of(*fn) + (fn->kind == DK::Fn ? "(" + args + ")" : "");
      }
      VectorFile vectors;
      std::string error;
      if (!read_vector_file(file, vectors, error)) {
        problems.push_back({vectors.missing ? Code::MOL0603 : Code::MOL0606, d.span, id + ", " + path + ": " + error});
        return;
      }
      if (vectors.cases.empty()) {
        problems.push_back({Code::MOL0606, d.span, id + ", " + path + ": it has no cases, so it checks nothing"});
        return;
      }
      std::string rows;
      for (size_t c = 0; c < vectors.cases.size(); c += 1) {
        const VectorCase& one = vectors.cases[c];
        std::string where = "case " + std::to_string(c);
        if (one.in.size() != params.size()) throw BadVector{where + ": it has " + std::to_string(one.in.size()) + " inputs, and this takes " + std::to_string(params.size())};
        std::string row = "    [";
        for (size_t i = 0; i < params.size(); i += 1) row += case_value(one.in[i], params[i]->resolved, where) + ", ";
        rows += row + case_value(one.out, out_type, where) + "],\n";
      }
      std::string name = prefix() + "vector_" + d.name;
      std::string out = "// vector " + d.name + ": " + std::to_string(vectors.cases.size()) + " cases from " + path + ". From " + source_line(d) + ".\nfunction " + name + "(report" + any() + ", samples_" + any() + ") {\n  const cases" + any() + " = [\n" + rows + "  ]\n";
      out += "  for (let i = 0; i < cases.length; i += 1) {\n    const c = cases[i]\n";
      out += "    report.check(M.same(" + call + ", c[" + std::to_string(params.size()) + "]), " + js_string(source_line(d) + " vector " + d.name + ", case") + ", i)\n  }\n}\n\n";
      checks_.push_back({name, out});
    } catch (const BadVector& bad) {
      problems.push_back({Code::MOL0606, d.span, id + ", " + path + ": " + bad.why});
    } catch (const Unsupported& u) {
      skip(d.span, id, u.reason);
    }
  }

  std::string lose_text(const Stmt& s) {
    Decl& wear = *s.wear;
    Decl* art = nullptr;
    Decl* var = nullptr;
    for (DeclP& m : cur_kind_->members) {
      if (m->kind == DK::Art && m->name == wear.name) art = m.get();
      if (m->kind == DK::Var && m->name == wear.bind) var = m.get();
    }
    Decl* recipe = art->value->type->decl;
    std::string path = js_string(s.name);
    if (s.a->kind == EK::Index) path = js_string(s.name + "[") + " + " + expr(*s.a->kids[1], kAdd + 1) + " + \"]\"";
    pending_writes_.insert(var->name);
    std::string target = column(var->name, var->vtype);
    return "{ const part = M.number_of(" + name_of(*recipe) + "$rows(" + column(art->name, nullptr) + "), " + path + "); if (part >= 0) " + target + " = " + as(*wear.value, var->vtype, 0) + " }";
  }

  void piece_rule(Decl& kind, Decl& rule, const std::string& table) {
    std::string id = kind.name + "." + rule.name;
    cur_kind_ = &kind;
    try {
      start_row();
      std::string cond;
      if (rule.every) {
        uses_tick_ = true;
        cond = pad(2) + "if (M.wrap(tick, " + convert(expr(*rule.every, 0), rule.every->type, project_.types->i64()) + ") !== 0n) continue\n";
      }
      if (rule.cond) {
        indent_ = 2;
        cond += pad(2) + "if (!(" + test(*rule.cond, 0) + ")) continue\n";
      }
      std::string body;
      saw_known_ = false;
      block(rule.body, 2, body);
      if (saw_known_) prelude_ = pad(2) + "M.known_at(" + js_string(kind.name) + ", r)\n" + prelude_;
      std::string fn = prefix() + "rule_" + kind.name + "_" + rule.name;
      (rule.paused ? world.paused : world.rules).push_back(fn + "(w." + world_name() + table + world_args() + ")");
      rules_ += "// rule " + rule.name + ". From " + source_line(rule) + ", " + id + ".\nexport function " + fn + "(t" + any() + row_params() + ") {\n  for (let r = 0; r < t.count; r += 1) {\n" + prelude_ + cond + body + "  }\n}\n\n";
      finish_row(table);
    } catch (const Unsupported& u) {
      skip(rule.span, id, u.reason);
    }
    in_rule_ = false;
  }

  Whole& w_;
  const Project& project_;
  Module& module_;
  const Reached& reached_;
  std::string source_;
  std::string fns_, rules_, recipes_, prelude_, spawns_, entries_text_;
  std::vector<std::pair<std::string, std::string>> checks_;
  std::map<const Decl*, std::set<std::string>> hoisted_;
  std::set<std::string> written_, pending_writes_, read_columns_;
  std::vector<Decl*> rule_faces_, rule_states_;
  std::map<const Expr*, std::string> query_face_;
  std::string row_face_;
  bool in_recipe_ = false, in_part_ = false, in_rule_ = false;
  bool uses_tick_ = false, uses_box_ = false;
  Decl* cur_kind_ = nullptr;
  int entries_ = 0, indent_ = 1, fold_depth_ = 0;
  std::vector<std::string> box_, face_members_;
  std::map<std::string, std::string> art_fields_;
  std::set<std::string> spawned_;
  std::map<std::string, std::vector<std::string>> tables_;
  std::vector<std::string> table_order_, rule_columns_;
  const Type* current_ret_ = nullptr;
};

void visit_const(Whole& w, Decl* d, std::set<Decl*>& seen, std::vector<Decl*>& out) {
  if (!seen.insert(d).second) return;
  for (Decl* read : d->reads) visit_const(w, read, seen, out);
  if (d->kind == DK::Const && w.consts.count(d) != 0) out.push_back(d);
}

std::string jq(const std::string& s) { return js_string(s); }

std::string desc_of(Whole& w, const Type* t) {
  switch (t->kind) {
    case TK::Bool: return "M.bool";
    case TK::Text: return "M.text";
    case TK::Int: return std::string("M.") + (t->is_signed ? "i" : "u") + std::to_string(t->bits);
    case TK::Float: return "M.real";
    case TK::Vec3: return "M.vec3";
    case TK::Row: return "M.row";
    case TK::List: return "M.list(" + desc_of(w, t->elem) + ")";
    case TK::Optional: return "M.opt(" + desc_of(w, t->elem) + ")";
    case TK::Array: return "M.arr(" + desc_of(w, t->elem) + ", " + std::to_string(t->size) + ")";
    default: return prefix_of(w.home[t->decl]->name) + t->decl->name + "$T";
  }
}

}  // namespace

LoweredTs lower_ts(const Project& project, const std::vector<Module*>& order, const Reached& reached, const std::string& entry_name, bool typed) {
  Whole whole{project, typed, {}, {}, {}, {}, {}, "", "", "", false, {}};
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) whole.home[d.get()] = m.get();
  }
  std::vector<std::unique_ptr<Lowering>> pieces;
  LoweredTs out;
  for (Module* m : order) {
    auto one = std::make_unique<Lowering>(whole, *m, reached);
    one->run();
    for (const NotLowered& n : one->skipped) out.skipped.emplace_back(m, n);
    for (const LowerProblem& p : one->problems) out.problems.emplace_back(m, p);
    pieces.push_back(std::move(one));
  }
  const std::string any = typed ? ": any" : "";
  std::string code = "// Generated by molten from " + entry_name + ". Change the source, not this file.\nimport M from './molten.js'\n\n";
  // "deterministic": false: the wall clock in seconds since the run started, and 32 bits of the machine's own randomness.
  if (whole.live) {
    code += "// \"deterministic\": false. `now` and `entropy()` are real-world input: a replay of this game plays, and proves nothing.\n"
            "const live$ = {\n  started: performance.now(),\n  now() { return (performance.now() - live$.started) / 1000 },\n"
            "  entropy() { const bits = new Uint32Array(1); crypto.getRandomValues(bits); return bits[0] },\n}\n\n";
  }
  code += whole.aliases;
  code += whole.descriptors;
  code += "\n// What the engine provides. A stub const is a slot here, and a stub fn a call, filled in by the host.\nexport const host" + any + " = {\n";
  for (Decl* d : whole.stubs) {
    if (d->kind == DK::Const && d->name.rfind("input.", 0) == 0) {
      code += "  " + jq(d->name) + ": M.zero(" + desc_of(whole, d->vtype) + "),\n";
    } else if (d->kind == DK::Fn) {
      bool nothing = d->vtype->kind == TK::Void || d->vtype->kind == TK::Any;
      code += "  " + jq(d->name) + ": () => " + (nothing ? "undefined" : "M.zero(" + desc_of(whole, d->vtype) + ")") + ",\n";
    }
  }
  code += "}\n\n";
  std::vector<Decl*> const_list;
  std::set<Decl*> seen;
  for (Module* m : order) {
    for (DeclP& d : m->decls) {
      if (d->kind == DK::Const && whole.consts.count(d.get()) != 0) visit_const(whole, d.get(), seen, const_list);
    }
  }
  std::string retune;
  for (Decl* d : const_list) {
    code += whole.consts[d] + "\n";
    out.consts.insert(d);
    if (whole.tune_values.count(d) != 0) retune += "  " + whole.tune_values[d] + "\n";
  }
  if (reached.tune != nullptr) code += "// Every tunable, from the kept values, and each const that reads one, for a fresh start.\nexport function retune()" + std::string(typed ? ": void" : "") + " {\n" + retune + "}\n\n";
  for (auto& p : pieces) code += p->body();

  // The whole world, and one tick over it, in the order molten_world.hpp has.
  bool any_world = false;
  for (auto& p : pieces) any_world = any_world || !p->world.rules.empty() || !p->world.ons.empty();
  auto all = [&](auto list) {
    for (auto& p : pieces) list(p->world);
  };
  code += "function world() {\n  return {\n    tick: 0n,\n";
  all([&](World& w) {
    for (const std::string& line : w.members) {
      std::string text = "    " + line + "\n";
      if (!typed) {
        size_t at;
        while ((at = text.find(" as any")) != std::string::npos) text.erase(at, 7);
      }
      code += text;
    }
  });
  code += "  }\n}\n\n// A new world: each state starts, and tables start empty.\nfunction start(w" + any + ") {\n";
  all([&](World& w) {
    for (const std::string& line : w.start) code += "  " + line + "\n";
  });
  code += "}\n\n// One tick: last tick's sends land, every rule runs, ends and spawns apply, and each face is taken.\nfunction step(w" + any + ") {\n";
  all([&](World& w) {
    for (const std::string& line : w.pauses) {
      std::string run;
      for (auto& other : pieces) {
        for (const std::string& paused : other->world.paused) run += "    " + paused + "\n";
      }
      code += "  if (" + line + ") {\n" + run + "    return\n  }\n";
    }
  });
  all([&](World& w) {
    if (!w.box.empty()) code += "  { const held = w." + w.box_name + "in; w." + w.box_name + "in = w." + w.box_name + "out; w." + w.box_name + "out = held }\n";
  });
  all([&](World& w) {
    for (const Queue& q : w.queues) {
      std::string queue = "w." + w.box_name + "in." + q.name;
      for (auto& other : pieces) {
        for (const On& on : other->world.ons) {
          if (on.event != q.event) continue;
          if (on.keys.empty()) code += "  for (const sent_ of " + queue + ") {\n    const e_ = sent_[1]\n    " + on.call + "\n  }\n";
          else code += "  M.deliver(" + queue + ", " + on.keys + ", (r_" + any + ", e_" + any + ") => { " + on.call + " })\n";
        }
      }
      code += "  " + queue + ".length = 0\n";
    }
  });
  all([&](World& w) {
    for (const std::string& line : w.rules) code += "  " + line + "\n";
  });
  all([&](World& w) {
    for (const std::string& line : w.apply) code += "  " + line + "\n";
  });
  all([&](World& w) {
    for (const std::string& line : w.faces) code += "  " + line + "\n";
  });
  code += "  w.tick += 1n\n}\n\n// What this frame draws and shows.\nfunction draw(w" + any + ") {\n";
  all([&](World& w) {
    for (const std::string& line : w.draws) code += "  " + line + "\n";
  });
  // The editor's shapes: a level with some hands them to the host; a play build always does, so one placed later shows.
  const bool level_shapes = project.level_decl != nullptr && (shapes_level(played_level(project)) || (reached.tune != nullptr && play_shapes(project)));
  // Transforms (EU1): a level with some carries them; a play build always does, so a rot placed later takes live.
  const bool level_xform = project.level_decl != nullptr && (xform_level(played_level(project)) || reached.tune != nullptr);
  if (level_shapes) code += level_xform ? "  for (const s of level_shapes$) host.draw_shape?.(s.key, s.at, s.node, s.turn)\n" : "  for (const s of level_shapes$) host.draw_shape?.(s.key, s.at, s.node)\n";
  bool ui = false;
  std::string ui_theme_lines, ui_calls, ui_kit;
  all([&](World& w) {
    ui = ui || w.ui;
    ui_theme_lines += w.ui_theme;
    ui_kit += w.ui_kit;
    for (const std::string& line : w.ui_draws) ui_calls += "  " + line + "\n";
  });
  if (ui) {
    code += "}\n\n// The UI layer's pass (M17): each screen builds its ScreenDoc into `ui`. The game never reads it.\nfunction draw_ui(w" + any + ", ui" + any + ") {\n  const t = M.ui.default_theme()\n" + ui_theme_lines +
            "  ui.theme = t\n" + (ui_kit.empty() ? "" : "  " + ui_kit + "\n") + "  ui.begin()\n" + ui_calls + "  ui.end()\n";
  }
  code += "}\n\n// What a tick does after its rules, for inputs that land between ticks.\nfunction settle(w" + any + ") {\n";
  all([&](World& w) {
    for (const std::string& line : w.apply) code += "  " + line + "\n";
    for (const std::string& line : w.faces) code += "  " + line + "\n";
  });
  code += "}\n\nfunction check_always(w" + any + ", report_" + any + ") {\n";
  all([&](World& w) {
    for (const std::string& line : w.always) code += "  " + line + "\n";
  });
  // A game with a level: its placed things spawn first, then `event begin` runs.
  bool level = false;
  std::vector<std::string> spawnable;
  for (const auto& m : order) {
    for (const DeclP& d : m->decls) level = level || (d.get() == project.level_decl && !played_level(project).empty());
  }
  all([&](World& w) {
    for (const Entry& e : w.spawns) spawnable.push_back(e.name);
  });
  code += "}\n\n";
  if (level) code += level_runtime_ts(project, spawnable, typed, level_shapes, level_xform);
  code += "function begin(w" + any + ", seed" + any + ") {\n" + (level ? "  level_start(w, level_text$)\n" : "");
  all([&](World& w) {
    for (const std::string& line : w.begin) code += "  " + line + "\n";
  });
  code += "}\n\nfunction lets(w" + any + ", v" + any + ") {\n";
  all([&](World& w) {
    for (const Table& t : w.tables) {
      if (!t.lets.empty()) code += "  v.lets_of(" + jq(t.name) + ")\n  " + t.lets + "\n";
    }
  });
  code += "}\n\nfunction set_input(name" + any + ", j" + any + ") {\n  if (!(name in host)) return false\n  host[name] = M.from_json(inputs[name], j, host[name])\n  return true\n}\n\n";
  std::string inputs;
  for (Decl* d : whole.stubs) {
    if (d->kind == DK::Const && d->name.rfind("input.", 0) == 0) inputs += "  " + jq(d->name) + ": " + desc_of(whole, d->vtype) + ",\n";
  }
  code += "const inputs" + any + " = {\n" + inputs + "}\n\n";
  auto entries = [&](const char* fn, std::vector<Entry> World::*list, const char* arg) {
    code += std::string("function ") + fn + "(w" + any + ", name" + any + ", " + arg + any + ") {\n";
    all([&](World& w) {
      for (const Entry& e : w.*list) code += "  if (name === " + jq(e.name) + ") {\n    " + e.body + "\n    return true\n  }\n";
    });
    code += "  return false\n}\n\n";
  };
  entries("do_send", &World::sends, "j");
  entries("do_spawn", &World::spawns, "j");
  bool attachments = false;
  all([&](World& w) { attachments = attachments || !w.attachments.empty(); });
  if (attachments) entries("do_attach", &World::attachments, "j");
  entries("do_action", &World::actions, "j");
  std::string tables;
  all([&](World& w) {
    for (const Table& t : w.tables) {
      tables += "  [" + jq(t.name) + ", " + jq(t.module) + ", " + jq(t.member) + ", [";
      for (const auto& c : t.columns) tables += "[" + jq(c[0]) + ", " + jq(c[1]) + ", M.list(" + c[2] + ")], ";
      tables += "]],\n";
    }
  });
  (void)any_world;
  std::string saves;
  all([&](World& w) {
    for (const Saved& s : w.saves) saves += "  [" + jq(s.store) + ", " + jq(s.name) + ", " + jq(s.member) + ", " + s.type + "],\n";
  });
  code += "const tables" + any + " = [\n" + tables + "]\n\n// What `save` keeps, in molten-save@1: its store, the var, its state's table and its type. Row 0 is the state.\nconst saves" + any + " = [\n" + saves + "]\n\nexport const game = { world, start, step, draw, settle, check_always, begin, lets, set_input, do_send, do_spawn, do_action, tables, saves" + (ui ? ", draw_ui" : "") + " }\n";
  std::string checks, calls;
  for (auto& p : pieces) {
    checks += p->checks();
    for (const std::string& name : p->check_names()) calls += "  " + name + "(report, samples)\n";
  }
  code += "\n" + checks + "// The vectors and always lines of the entry. Every check goes through the same report as C++.\nexport function check_all(report" + any + ", samples" + any + " = 4096n) {\n" + calls + "}\n";
  // The game's cameras (M16): the rig in world(), run after each tick. Nothing for a game with no camera line.
  camera_into_ts(camera_plan(project, nullptr), code);
  out.code = std::move(code);
  return out;
}

// The rest of dmath is a few dozen KB of a file that may ship, so only a game that calls it carries it.
std::string ts_runtime_for(const std::string& code) {
  std::string out = kTsRuntime;
  bool used = code.find("M.d") != std::string::npos && std::regex_search(code, std::regex("M\\.d(tan|atan2?|exp|log2?|log10|pow|cbrt|asin|acos|hypot)\\("));
  auto put = [&](const std::string& mark, const std::string& text) { out.replace(out.find(mark), mark.size(), used ? text : ""); };
  put("/*DMATH*/", MOLTEN_DMATH_JS);
  put("/*DMATH-NAMES*/", MOLTEN_DMATH_NAMES);
  // The UI layer's runtime (M17), only for a game on it.
  used = code.find("function draw_ui(") != std::string::npos;
  put("/*UI*/", ui_js(code.find("ui.kit_use(") != std::string::npos));
  put("/*UI-NAMES*/", "ui, ");
  put("/*UI-GAME*/", "  g.ui = new ui.Layer()\n");
  put("/*UI-FNS*/", "// A replay's `ui` line goes to the UI layer as a player's input would; what it fires is applied as an action.\n"
                    "function ui_input(g, j) {\n"
                    "  const input = ui.input_of(j.ui)\n"
                    "  if (input === ui.IN.NONE) return false\n"
                    "  if (input === ui.IN.POINT) g.ui.layout(Number(j.w ?? 1280), Number(j.h ?? 720))\n"
                    "  for (const f of g.ui.route(input, Number(j.x ?? 0), Number(j.y ?? 0))) {\n"
                    "    if (!g.G.do_action(g.w, f.action, JSON.parse(f.value === '' ? '{}' : f.value))) return false\n"
                    "    g.G.settle(g.w)\n"
                    "    g.G.draw_ui(g.w, g.ui)\n"
                    "  }\n"
                    "  return true\n"
                    "}\n\n");
  put("/*UI-INPUT*/", "\n  else if (has('ui')) known = ui_input(g, j)");
  put("/*UI-FRAME*/", "  g.ui.tick()\n  g.G.draw_ui(g.w, g.ui)\n");
  put("/*UI-NAME*/", " + (j.ui ?? '')");
  return out;
}

// The page, with the UI layer's pass and input for a game on it (M17): an overlay canvas over the view, the layer painted
// there after the host's picture, keys and clicks routed to it first. Any other game's page is as it was.
std::string ts_page_for(const std::string& code) {
  std::string out = kTsPage;
  const bool ui = code.find("function draw_ui(") != std::string::npos;
  auto put = [&](const std::string& mark, const std::string& text) { out.replace(out.find(mark), mark.size(), ui ? text : ""); };
  put("/*UI-IMPORT*/", "import { ui as layer_ui } from './molten.js'\n");
  put("/*UI-SETUP*/", ui_page_js(code.find("ui.kit_use(") != std::string::npos));
  put("/*UI-PAINT-FAST*/", "\n    layer.paint(player.g)");
  put("/*UI-PAINT*/", "\n      layer.paint(g)");
  put("/*UI-TAKEN*/", "    if (layer.queue.length) taken = true\n");
  put("/*UI-TAKE*/", "...layer.take()");
  return out;
}

bool write_ts_run(const LoweredTs& lowered, const std::string& dir, const std::string& host_js, std::string& error) {
  std::error_code ec;
  fs::create_directories(dir, ec);
  fs::path at(dir);
  std::ofstream(at / "game.ts", std::ios::binary) << lowered.code;
  std::ofstream(at / "molten.js", std::ios::binary) << ts_runtime_for(lowered.code);
  std::ofstream(at / "molten.d.ts", std::ios::binary) << kTsRuntimeTypes;
  if (!host_js.empty()) std::ofstream(at / "host.js", std::ios::binary) << host_js;
  std::string main_text = kTsRunMain;
  main_text.replace(main_text.find("GAME_FILE"), 9, "game.ts");
  std::ofstream(at / "run.mjs", std::ios::binary) << main_text;
  std::ofstream(at / "run", std::ios::binary) << "#!/bin/sh\nexec node --no-warnings \"$(dirname \"$0\")/run.mjs\" \"$@\"\n";
  fs::permissions(at / "run", fs::perms::owner_all, fs::perm_options::add, ec);
  if (ec) error = "can't mark the run as a program";
  return error.empty();
}

namespace {

struct Lowered {
  LoweredTs ts;
  Project project;
  std::string entry;
};

// Loads and lowers an entry as a tools build: every stored field is a column, as the replay digest needs.
// With --play, its tunables too: the table and `tune` go on the end of the code, and `tunables` gets tunables.json.
int lower_entry(const std::string& entry, const Args& a, bool typed, LoweredTs& out, std::string& name, std::string* tunables = nullptr) {
  Project project;
  Diagnostics diags;
  if (load_project({entry}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  // A play build checks its folded consts again as ranges first: what's lowered then holds across them.
  TunePlan plan;
  if (a.play) plan = plan_tunables(project, {entry}, &diags);
  Module* module = nullptr;
  for (auto& m : project.modules) {
    if (project.files[size_t(m->file)].requested) module = m.get();
  }
  if (module == nullptr) return tool_error(Code::MOL0603, entry, "can't read " + entry, a.json);
  Reached reached = reach_from(project, *module, whole_game_entry(*module) || a.keep_all);
  reached.tools = true;
  if (a.play) reached.tune = &plan;
  std::vector<Module*> order = {module};
  std::map<Module*, LoweredCpp> cpp;
  lower_all(project, reached, order, cpp);
  out = lower_ts(project, order, reached, base_name(entry), typed);
  if (a.play && tunables != nullptr) {
    std::string source = source_digest(project, read_file(sidecar_path(entry, ".host.hpp")));
    std::vector<TuneItem> listed = tune_items(project, plan, order, out.consts);
    out.code += tune_table_ts(project, listed, source) + state_ts();
    *tunables = tunables_json(project, listed, entry, source);
  }
  Items problems, skipped;
  for (auto& [m, p] : out.problems) {
    Diagnostics found;
    found.add(p.code, p.span, p.message);
    problems.emplace_back(found.all()[0], project.files[size_t(m->file)].path);
  }
  for (auto& [m, n] : out.skipped) {
    Diagnostics found;
    found.add(Code::MOL0601, n.span, n.piece + ": " + n.reason);
    skipped.emplace_back(found.all()[0], project.files[size_t(m->file)].path);
  }
  if (!problems.empty()) return report(problems, a.json, "error", false);
  if (!skipped.empty() && !a.partial) return report(skipped, a.json, "error", false);
  name = module->short_name;
  return -1;
}

}  // namespace

int run_build_ts(const Args& a) {
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  LoweredTs lowered;
  std::string name, tunables;
  int code = lower_entry(a.plain[0], a, true, lowered, name, &tunables);
  if (code != -1) return code;
  std::string error;
  if (!write_ts_run(lowered, a.out, "", error)) return tool_error(Code::MOL0603, a.out, error, a.json);
  if (a.play) std::ofstream(fs::path(a.out) / "tunables.json", std::ios::binary) << tunables;
  if (a.json) std::printf("{\"ok\":true,\"diagnostics\":[%s]}\n", notices_json(false).c_str());
  else print_notices();
  return 0;
}

// `--target browser`: plain JS beside a page, with no WASM. A replay goes beside it for the page to play.
int run_build_browser(const Args& a) {
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  const std::string& entry = a.plain[0];
  LoweredTs lowered;
  std::string name, tunables;
  int code = lower_entry(entry, a, false, lowered, name, &tunables);
  if (code != -1) return code;
  fs::path dir(a.out);
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (a.play) std::ofstream(dir / "tunables.json", std::ios::binary) << tunables;
  std::ofstream(dir / "game.js", std::ios::binary) << lowered.code;
  std::ofstream(dir / "molten.js", std::ios::binary) << ts_runtime_for(lowered.code);
  std::ofstream(dir / "index.html", std::ios::binary) << ts_page_for(lowered.code);
  fs::path host = sidecar_path(entry, ".host.js");
  bool has_host = false;
  std::string host_text = read_file(host.string(), &has_host);
  // A level with the editor's shapes (or any level, in a play build): @keel-engine/shapes beside the page, as plain JS, and
  // shape_view.js, which meshes and draws them. The plain view draws them; a host of the game's own can import shape_view.js.
  const bool shapes = lowered.code.find("host.draw_shape?.(") != std::string::npos;
  if (shapes) {
    const fs::path from = fs::path(target_list().folder).parent_path().parent_path() / "packages/shapes/browser";
    fs::create_directories(dir / "shapes", ec);
    fs::copy(from, dir / "shapes", fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec || !fs::exists(dir / "shapes/index.js")) return tool_error(Code::MOL0603, a.out, "can't put @keel-engine/shapes beside the page from " + from.string() + ": node packages/shapes/tools/browser.mjs makes it", a.json);
    std::ofstream(dir / "shape_view.js", std::ios::binary) << (turned_shapes(lowered.code) ? shape_view_turned() : std::string(kTsShapeView));
  }
  std::string shapes_host = kTsShapesHost;
  if (turned_shapes(lowered.code)) shapes_host = turned_host(shapes_host);
  std::ofstream(dir / "host.js", std::ios::binary) << (has_host ? host_text : shapes ? shapes_host : std::string(kTsHost));
  if (!a.opt("replay").empty()) {
    bool ok = false;
    std::string replay = read_file(a.opt("replay"), &ok);
    if (!ok) return tool_error(Code::MOL0603, a.opt("replay"), "can't read this replay", a.json);
    std::ofstream(dir / "replay.json", std::ios::binary) << replay;
  }
  long long bytes = (long long)(fs::file_size(dir / "game.js") + fs::file_size(dir / "molten.js") + fs::file_size(dir / "index.html") + fs::file_size(dir / "host.js"));
  JsonValue out;
  out.set("ok").kind = JsonValue::Bool;
  out.set("ok").yes = true;
  out.set("rom") = json_text((dir / "index.html").string());
  out.set("romBytes") = json_number(bytes);
  if (a.json) std::puts(with_notices(write_json(out)).c_str());
  else std::printf("%s: %lld bytes, no WASM\n", (dir / "index.html").c_str(), bytes), print_notices();
  return 0;
}

}  // namespace molten
