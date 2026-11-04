// M16: cameras. cameras.hpp says what each piece is. The rig is written twice, C++ and TS, line for line in the same order of
// operations: doubles with + - * / and sqrt, and the engine's own dsin and dcos (fdlibm, the same in both), so the two give
// the same bits at every tick. test/cameras holds them to it.
#include "cameras.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

#include "ast.hpp"
#include "format.hpp"
#include "json.hpp"
#include "project_file.hpp"

namespace molten {

namespace {

// Every param any kind has, in one order: the rig keeps each camera's as an array this long.
const std::vector<std::string>& slots() {
  static const std::vector<std::string> s = {"distance", "height", "yaw", "pitch", "spin", "lag", "dead_x", "dead_y", "min_x", "min_y", "max_x",
                                             "max_y", "shake", "shake_seed", "offset_x", "offset_y", "offset_z", "fov", "size", "lock_y", "y", "ticks"};
  return s;
}
int slot_of(const std::string& name) {
  const auto& s = slots();
  auto it = std::find(s.begin(), s.end(), name);
  return it == s.end() ? -1 : int(it - s.begin());
}

std::vector<std::pair<const char*, double>> with_common(std::vector<std::pair<const char*, double>> own, double fov) {
  const std::pair<const char*, double> common[] = {{"lag", 0}, {"dead_x", 0}, {"dead_y", 0}, {"min_x", 0}, {"min_y", 0}, {"max_x", 0}, {"max_y", 0}, {"shake", 0},
                                                   {"shake_seed", 1}, {"offset_x", 0}, {"offset_y", 0}, {"offset_z", 0}, {"fov", fov}, {"size", 0}};
  for (const auto& c : common) {
    bool has = false;
    for (const auto& o : own) has = has || std::string(o.first) == c.first;
    if (!has) own.push_back(c);
  }
  return own;
}

std::string num(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.17g", v);
  std::string s = b;
  if (s.find_first_of(".eEn") == std::string::npos) s += ".0";
  return s;
}
// For people: the shortest that reads back the same.
std::string short_num(double v) {
  for (int p = 1; p <= 17; p += 1) {
    char b[40];
    std::snprintf(b, sizeof b, "%.*g", p, v);
    if (std::strtod(b, nullptr) == v) return b;
  }
  return num(v);
}

const char* kEases[] = {"linear", "ease_in", "ease_out", "smooth"};
int ease_id(const std::string& e) {
  for (int i = 0; i < 4; i += 1) {
    if (e == kEases[i]) return i;
  }
  return -1;
}

const Decl* find_top(const Project& p, DK kind, const std::string& name, const Module** home = nullptr) {
  for (const auto& m : p.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind == kind && d->name == name) {
        if (home != nullptr) *home = m.get();
        return d.get();
      }
    }
  }
  return nullptr;
}
// A stored field of a kind or a state: key, in or var. Its type's name, or null.
const Decl* field_of(const Decl& owner, const std::string& name) {
  for (const DeclP& m : owner.members) {
    if ((m->kind == DK::Key || m->kind == DK::In || m->kind == DK::Var) && m->name == name) return m.get();
  }
  return nullptr;
}
bool numeric_type(const Project& p, const Decl& f) {
  if (!f.type || f.type->elem || f.type->optional) return false;
  static const std::set<std::string> whole = {"num", "int", "real", "u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64", "bool"};
  return whole.count(f.type->name) != 0 || find_top(p, DK::TypeEnum, f.type->name) != nullptr;
}
bool literal(const Expr& e, double& out) {
  if (e.kind == EK::Paren) return literal(*e.kids[0], out);
  if (e.kind == EK::Int || e.kind == EK::Float) {
    out = std::strtod(e.text.c_str(), nullptr);
    if (e.text.rfind("0x", 0) == 0 || e.text.rfind("0X", 0) == 0) out = double(std::strtoull(e.text.c_str() + 2, nullptr, 16));
    return true;
  }
  if (e.kind == EK::Bool) {
    out = e.text == "true" ? 1 : 0;
    return true;
  }
  if (e.kind == EK::Unary && e.text == "-" && literal(*e.kids[0], out)) {
    out = -out;
    return true;
  }
  return false;
}

// Lowers a camera's `when` to the same expression in C++ and TS, over v[] (each state field it reads, row 0) and tick.
struct When {
  const Project& p;
  CameraPlan& plan;
  std::string why;
  Span at;
  int value(const std::string& table, const std::string& module, const std::string& column) {
    for (size_t i = 0; i < plan.values.size(); i += 1) {
      if (plan.values[i].table == table && plan.values[i].module == module && plan.values[i].column == column) return int(i);
    }
    plan.values.push_back({table, module, column});
    return int(plan.values.size()) - 1;
  }
  bool fail(const Expr& e, const std::string& w) {
    if (why.empty()) why = w, at = e.span;
    return false;
  }
  // The enum a state field holds, for a bare member name beside it.
  std::string enum_of(const Expr& e) {
    if (e.kind != EK::Field || e.kids[0]->kind != EK::Name) return "";
    const Decl* state = find_top(p, DK::State, e.kids[0]->text);
    const Decl* f = state != nullptr ? field_of(*state, e.text) : nullptr;
    return f != nullptr && f->type && find_top(p, DK::TypeEnum, f->type->name) != nullptr ? f->type->name : "";
  }
  bool go(const Expr& e, std::string& cpp, std::string& ts, const std::string& hint = "") {
    double n = 0;
    if (literal(e, n)) {
      cpp = ts = num(n);
      return true;
    }
    switch (e.kind) {
      case EK::Paren: {
        std::string c, t;
        if (!go(*e.kids[0], c, t, hint)) return false;
        cpp = "(" + c + ")", ts = "(" + t + ")";
        return true;
      }
      case EK::Name: {
        if (e.text == "tick") {
          cpp = "tick", ts = "tick";
          return true;
        }
        if (!hint.empty()) {
          const Decl* en = find_top(p, DK::TypeEnum, hint);
          for (size_t i = 0; en != nullptr && i < en->names.size(); i += 1) {
            if (en->names[i] == e.text) {
              cpp = ts = num(double(i));
              return true;
            }
          }
        }
        if (const Decl* c = find_top(p, DK::Const, e.text); c != nullptr && c->value && literal(*c->value, n)) {
          cpp = ts = num(n);
          return true;
        }
        return fail(e, "`" + e.text + "` isn't a state's field, a const with a number, an enum member beside its field, or tick");
      }
      case EK::Field: {
        if (e.kids[0]->kind != EK::Name) return fail(e, "a camera's `when` reads a state's field: `play.mode`");
        const Module* home = nullptr;
        const Decl* state = find_top(p, DK::State, e.kids[0]->text, &home);
        if (state == nullptr) return fail(e, "`" + e.kids[0]->text + "` isn't a state: a camera's `when` reads states' fields, row 0");
        const Decl* f = field_of(*state, e.text);
        if (f == nullptr || !numeric_type(p, *f)) return fail(e, "`" + e.kids[0]->text + "." + e.text + "` isn't a stored number, bool or enum field of the state");
        const int i = value(state->name, home->name, e.text);
        cpp = "v[" + std::to_string(i) + "]", ts = "v[" + std::to_string(i) + "]";
        return true;
      }
      case EK::Unary: {
        std::string c, t;
        if (!go(*e.kids[0], c, t)) return false;
        if (e.text == "!") cpp = "double(double(" + c + ") == 0)", ts = "+(+(" + t + ") === 0)";
        else cpp = "-double(" + c + ")", ts = "-(+(" + t + "))";
        return true;
      }
      case EK::Binary: {
        static const std::set<std::string> ops = {"==", "!=", "<", "<=", ">", ">=", "and", "or", "+", "-", "*", "/"};
        if (ops.count(e.text) == 0) return fail(e, "a camera's `when` takes == != < <= > >= and or ! + - * /, not `" + e.text + "`");
        const std::string left_enum = enum_of(*e.kids[0]), right_enum = enum_of(*e.kids[1]);
        std::string lc, lt, rc, rt;
        if (!go(*e.kids[0], lc, lt, right_enum) || !go(*e.kids[1], rc, rt, left_enum)) return false;
        std::string op = e.text, ot = e.text;
        if (e.text == "==") ot = "===";
        if (e.text == "!=") ot = "!==";
        if (e.text == "and" || e.text == "or") {
          op = e.text == "and" ? "&&" : "||";
          cpp = "(double(" + lc + ") != 0 " + op + " double(" + rc + ") != 0)";
          ts = "(+(" + lt + ") !== 0 " + op + " +(" + rt + ") !== 0)";
        } else {
          // A comparison's bool is 1 or 0 in sums, in both.
          cpp = "(double(" + lc + ") " + op + " double(" + rc + "))";
          ts = "(+(" + lt + ") " + ot + " +(" + rt + "))";
        }
        return true;
      }
      default:
        return fail(e, "a camera's `when` reads states' fields, consts, enum members and tick, with comparisons, and, or, ! and sums");
    }
  }
};

std::string kind_list() {
  std::string out;
  for (const CamKind& k : camera_kinds()) out += (out.empty() ? "" : ", ") + std::string(k.name);
  return out;
}

}  // namespace

const std::vector<CamKind>& camera_kinds() {
  static const std::vector<CamKind> kinds = {
      {"follow", "", true, with_common({{"distance", 100}}, 60), false},
      {"orbit", "", false, with_common({{"distance", 200}, {"height", 0}, {"yaw", 0}, {"pitch", 30}, {"spin", 0.5}}, 60), false},
      {"first_person", "fps", false, with_common({{"height", 1.7}, {"yaw", 0}, {"pitch", 0}}, 75), false},
      {"third_person", "tps", false, with_common({{"distance", 6}, {"height", 2}, {"yaw", 0}, {"pitch", 15}, {"lag", 3}}, 60), false},
      {"top_down", "", true, with_common({{"distance", 100}, {"pitch", 90}}, 60), false},
      {"side_scroller", "", true, with_common({{"distance", 100}, {"lock_y", 0}, {"y", 0}}, 60), false},
      {"iso", "", false, with_common({{"distance", 500}, {"yaw", 45}, {"pitch", 35.264389682754654}, {"size", 200}}, 0), false},
      {"rts", "", false, with_common({{"distance", 400}, {"yaw", 0}, {"pitch", 55}}, 50), false},
      {"rail", "", false, with_common({}, 60), true},
      {"cinematic", "", false, with_common({{"ticks", 120}}, 60), true},
  };
  return kinds;
}

const CamKind* camera_kind(const std::string& name) {
  for (const CamKind& k : camera_kinds()) {
    if (name == k.name || (*k.also != 0 && name == k.also)) return &k;
  }
  return nullptr;
}

bool CameraPlan::reads() const {
  return std::any_of(cams.begin(), cams.end(), [](const CamPlan& c) { return c.read; });
}

CameraPlan camera_plan(const Project& project, Diagnostics* d) {
  CameraPlan plan;
  const auto add = [&](Code code, const Span& at, const std::string& why) {
    if (d != nullptr) d->add(code, at, why);
  };
  // The kinds it may use: molten.json's "cameras", then each `cameras` line.
  std::vector<std::pair<std::string, Span>> listed;
  for (const SourceFile& f : project.files) {
    if (!f.requested) continue;
    const ProjectFile pf = find_project_file(f.path);
    if (pf.found && pf.has_cameras) {
      plan.listed = true;
      for (const std::string& k : pf.cameras) listed.emplace_back(k, Span{});
    }
    break;
  }
  for (const auto& m : project.modules) {
    for (const DeclP& dl : m->decls) {
      if (dl->kind != DK::Cameras) continue;
      plan.listed = true;
      for (const std::string& k : dl->names) listed.emplace_back(k, dl->span);
    }
  }
  for (const auto& [k, at] : listed) {
    const CamKind* kind = camera_kind(k);
    if (kind == nullptr) {
      add(Code::MOL0902, at, "`" + k + "` isn't a camera kind: " + kind_list() + " (fps and tps are first_person and third_person)");
      continue;
    }
    if (std::find(plan.allowed.begin(), plan.allowed.end(), kind->name) == plan.allowed.end()) plan.allowed.push_back(kind->name);
  }
  std::set<std::string> names;
  for (const auto& m : project.modules) {
    for (const DeclP& dp : m->decls) {
      if (dp->kind != DK::Camera) continue;
      const Decl& dl = *dp;
      CamPlan c;
      c.decl = &dl;
      c.name = dl.name;
      c.written = dl.label;
      c.file = project.files[size_t(m->file)].path;
      c.file = c.file.substr(c.file.find_last_of("/\\") == std::string::npos ? 0 : c.file.find_last_of("/\\") + 1);
      c.line = dl.span.line;
      if (!names.insert(dl.name).second) add(Code::MOL0202, dl.span, "`" + dl.name + "` is already a camera");
      const CamKind* kind = camera_kind(dl.label);
      if (kind == nullptr) {
        add(Code::MOL0902, dl.span, "`" + dl.label + "` isn't a camera kind: " + kind_list() + " (fps and tps are first_person and third_person)");
        continue;
      }
      c.kind = kind->name;
      c.kind_id = int(kind - camera_kinds().data());
      c.flat = kind->flat;
      if (std::find(plan.allowed.begin(), plan.allowed.end(), c.kind) == plan.allowed.end()) {
        std::string have;
        for (const std::string& a : plan.allowed) have += (have.empty() ? "" : ", ") + a;
        add(Code::MOL0901, dl.span, "camera " + dl.name + " is " + c.kind + (plan.listed ? ", and this game lists only " + (have.empty() ? std::string("no kinds") : have) : ", and this game lists no camera kinds") +
                                        ": add it to molten.json's \"cameras\" or a `cameras " + c.kind + "` line");
      }
      // The target.
      if (dl.target) {
        const Expr& t = *dl.target;
        const Expr* base = &t;
        if (t.kind == EK::Index) {
          base = t.kids[0].get();
          double key = 0;
          if (!literal(*t.kids[1], key)) {
            add(Code::MOL0902, t.span, "a camera's target is `Kind[KEY]` with a number for its key, `Kind` or a state");
            continue;
          }
          c.keyed = true, c.key = key;
        }
        if (base->kind != EK::Name) {
          add(Code::MOL0902, t.span, "a camera's target is `Kind[KEY]`, `Kind` (its first row) or a state");
          continue;
        }
        const Module* home = nullptr;
        const Decl* owner = find_top(project, DK::Kind, base->text, &home);
        if (owner == nullptr) owner = find_top(project, DK::State, base->text, &home);
        if (owner == nullptr) {
          add(Code::MOL0902, t.span, "`" + base->text + "` isn't a kind or a state: a camera follows one");
          continue;
        }
        if (c.keyed) {
          for (const DeclP& f : owner->members) {
            if (f->kind == DK::Key) c.key_column = f->name;
          }
          if (owner->kind != DK::Kind || c.key_column.empty()) {
            add(Code::MOL0902, t.span, "`" + base->text + "` has no key: `" + base->text + "` alone follows its first row");
            continue;
          }
        }
        const auto numeric = [&](const char* n) { const Decl* f = field_of(*owner, n); return f != nullptr && numeric_type(project, *f); };
        if (numeric("x") && numeric("y")) {
          c.z = numeric("z") ? "z" : "";
        } else {
          const Decl* at = field_of(*owner, "at");
          if (at == nullptr) at = field_of(*owner, "pos");
          if (at == nullptr || !at->type || at->type->name != "Vec3") {
            add(Code::MOL0902, t.span, "`" + base->text + "` has no `x` and `y` (or an `at` or `pos` Vec3) for a camera to follow");
            continue;
          }
          c.at = at->name, c.x.clear(), c.y.clear();
        }
        if (numeric("yaw")) c.yaw = "yaw";
        c.table = owner->name, c.module = home->name;
        c.target_text = format_expr(t);
      } else if (!kind->path) {
        add(Code::MOL0902, dl.span, "camera " + dl.name + " is " + c.kind + ", which follows something: `on Kind[KEY]`, `on Kind` or `on STATE`");
        continue;
      }
      // Params: every one its kind has, the source's where it says.
      for (const auto& [n, v] : kind->params) c.params.emplace_back(n, v);
      bool bad = false;
      for (const FieldInit& f : dl.fields) {
        if (kind->path && f.name == "path") {
          if (!f.value || f.value->kind != EK::Str || !f.value->parts.empty()) {
            add(Code::MOL0902, f.span, "a path is a string of points, \"x y z; x y z\"");
            bad = true;
            continue;
          }
          c.path_text = f.value->text.substr(1, f.value->text.size() - 2);
          std::istringstream points(c.path_text);
          for (std::string point; std::getline(points, point, ';');) {
            std::istringstream xyz(point);
            double a, b, z;
            std::string extra;
            if (!(xyz >> a >> b >> z) || (xyz >> extra)) {
              add(Code::MOL0902, f.span, "each point of a path is three numbers, x y z: `" + point + "` isn't");
              bad = true;
              break;
            }
            c.path.insert(c.path.end(), {a, b, z});
          }
          c.written_params.insert("path");
          continue;
        }
        auto it = std::find_if(c.params.begin(), c.params.end(), [&](const auto& p) { return p.first == f.name; });
        if (it == c.params.end()) {
          std::string has;
          for (const auto& p : c.params) has += (has.empty() ? "" : ", ") + p.first;
          add(Code::MOL0902, f.span, "a " + c.kind + " camera has no `" + f.name + "`: it has " + has + (kind->path ? " and path" : ""));
          bad = true;
          continue;
        }
        double v = 0;
        if (!f.value || !literal(*f.value, v)) {
          add(Code::MOL0902, f.span, "`" + f.name + "` is a number, written as one: a camera's params are tunables");
          bad = true;
          continue;
        }
        it->second = v;
        c.written_params.insert(f.name);
      }
      if (kind->path && c.path.empty() && !bad) {
        add(Code::MOL0902, dl.span, "a " + c.kind + " camera moves along a path: `{ path: \"0 0 100; 200 0 100\" }`");
        bad = true;
      }
      if (dl.every) {
        double n = 0;
        if (!literal(*dl.every, n) || n < 1 || n != std::floor(n) || n > 1e6) {
          add(Code::MOL0902, dl.every->span, "a blend takes a whole number of ticks, 1 or more");
          bad = true;
        }
        c.blend = int(n);
        if (!dl.bind.empty()) c.ease = dl.bind;
        if (ease_id(c.ease) < 0) {
          add(Code::MOL0902, dl.span, "`" + c.ease + "` isn't an ease: linear, ease_in, ease_out or smooth");
          bad = true;
        }
      }
      c.cut = dl.rank == "cut";
      c.read = dl.back;
      if (dl.cond) {
        When w{project, plan, "", {}};
        if (!w.go(*dl.cond, c.when_cpp, c.when_ts)) {
          add(Code::MOL0902, w.at, w.why);
          bad = true;
        }
        c.when_text = format_expr(*dl.cond);
      }
      if (!bad) plan.cams.push_back(std::move(c));
    }
  }
  return plan;
}

void check_cameras(Project& project, Diagnostics& d) {
  bool any = false;
  for (const auto& m : project.modules) {
    for (const DeclP& dl : m->decls) any = any || dl->kind == DK::Camera || dl->kind == DK::Cameras;
  }
  if (any) camera_plan(project, &d);
}

std::string camera_as(const std::string& kind, const std::string& cls, std::string* why) {
  const bool tiles = cls == "tiles-8" || cls == "tiles-16";
  if (!tiles) {
    if (why != nullptr) *why = "";
    return kind;
  }
  // A tiles machine draws a scroll position: the look point's x and y.
  if (kind == "follow" || kind == "side_scroller" || kind == "top_down") {
    if (why != nullptr) *why = "";
    return kind;
  }
  std::string as = kind == "first_person" ? "top_down" : "follow";
  if (why != nullptr) {
    if (kind == "rail" || kind == "cinematic") *why = cls + " draws a scroll position, not a view: the " + kind + " camera's look point scrolls along its path's x and y, as a follow camera";
    else *why = cls + " draws a scroll position, not a view: the " + kind + " camera's look point is scrolled to, as a " + as + " camera, with no turn, pitch or height";
  }
  return as;
}

std::string camera_json(const CamPlan& c) {
  std::string params;
  for (const auto& [n, v] : c.params) params += (params.empty() ? "" : ", ") + json_string(n) + ": " + short_num(v);
  std::string path = "null";
  if (!c.path.empty()) {
    path = "[";
    for (size_t i = 0; i < c.path.size(); i += 3) path += std::string(i > 0 ? ", " : "") + "[" + short_num(c.path[i]) + ", " + short_num(c.path[i + 1]) + ", " + short_num(c.path[i + 2]) + "]";
    path += "]";
  }
  std::string target = "null";
  if (!c.table.empty()) target = json_string(c.keyed ? c.table + "#" + short_num(c.key) : c.table);
  const std::string transition = c.blend > 0 ? "{\"blend\": " + std::to_string(c.blend) + ", \"ease\": " + json_string(c.ease) + "}" : std::string("{\"cut\": true}");
  return "{\"id\": " + json_string("camera:" + c.name) + ", \"name\": " + json_string(c.name) + ", \"kind\": " + json_string(c.kind) + ", \"target\": " + target +
         ", \"when\": " + (c.when_text.empty() ? std::string("null") : json_string(c.when_text)) + ", \"transition\": " + transition + ", \"read\": " + (c.read ? "true" : "false") +
         ", \"params\": {" + params + "}, \"path\": " + path + ", \"file\": " + json_string(c.file) + ", \"line\": " + std::to_string(c.line) + "}";
}

std::string cameras_json(const CameraPlan& plan, const std::string& entry) {
  std::string out = "{\n  \"schema\": \"molten-cameras@1\",\n  \"entry\": " + json_string(entry) + ",\n  \"kinds\": [";
  for (size_t i = 0; i < plan.allowed.size(); i += 1) out += (i > 0 ? ", " : "") + json_string(plan.allowed[i]);
  out += "],\n  \"cameras\": [";
  for (size_t i = 0; i < plan.cams.size(); i += 1) out += std::string(i > 0 ? "," : "") + "\n    " + camera_json(plan.cams[i]);
  return out + (plan.cams.empty() ? "" : "\n  ") + "]\n}\n";
}

std::string camera_support_json(const CameraPlan& plan, const std::string& cls) {
  std::string out = "[";
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    std::string why;
    const std::string as = camera_as(plan.cams[i].kind, cls, &why);
    const bool tiles = cls == "tiles-8" || cls == "tiles-16";
    out += std::string(i > 0 ? ", " : "") + "{\"name\": " + json_string(plan.cams[i].name) + ", \"kind\": " + json_string(plan.cams[i].kind) + ", \"as\": " + json_string(as) +
           ", \"draws\": \"" + (tiles ? "scroll" : "view") + "\", \"outcome\": \"" + (as == plan.cams[i].kind ? "exact" : "nearest") + "\"" + (why.empty() ? "" : ", \"why\": " + json_string(why)) + "}";
  }
  return out + "]";
}

// ---------------------------------------------------------------------------------------------------------------------
// The rig. One kind's frame is `frame_of`'s case for it; only the kinds a game uses are written.

namespace {

std::string slot_consts(bool ts) {
  std::string out;
  for (size_t i = 0; i < slots().size(); i += 1) {
    out += ts ? "const cams$P_" + slots()[i] + " = " + std::to_string(i) + "\n" : "inline constexpr int P_" + slots()[i] + " = " + std::to_string(i) + ";\n";
  }
  return out;
}

std::string param_rows(const CameraPlan& plan, bool ts) {
  std::string out;
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    std::vector<double> row(slots().size(), 0);
    for (const auto& [n, v] : plan.cams[i].params) row[size_t(slot_of(n))] = v;
    std::string r;
    for (size_t k = 0; k < row.size(); k += 1) r += (k > 0 ? ", " : "") + num(row[k]);
    out += (i > 0 ? ",\n" : "") + std::string(ts ? "  [" : "    {") + r + (ts ? "]" : "}");
  }
  return out;
}

std::string path_rows(const CameraPlan& plan, bool ts) {
  std::string out;
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    std::string r;
    for (size_t k = 0; k < plan.cams[i].path.size(); k += 1) r += (k > 0 ? ", " : "") + num(plan.cams[i].path[k]);
    out += (i > 0 ? ",\n" : "") + std::string(ts ? "  [" : "    {") + r + (ts ? "]" : "}");
  }
  return out;
}

std::string int_row(const CameraPlan& plan, int (*f)(const CamPlan&)) {
  std::string out;
  for (size_t i = 0; i < plan.cams.size(); i += 1) out += (i > 0 ? ", " : "") + std::to_string(f(plan.cams[i]));
  return out;
}

bool uses(const CameraPlan& plan, const char* kind) {
  return std::any_of(plan.cams.begin(), plan.cams.end(), [&](const CamPlan& c) { return c.kind == kind; });
}

// --- C++ ---

const char* kCppHead = R"CPP(// molten_camera.hpp: this game's cameras (M16), run after every tick. Written by molten. Change the source, not this file.
// The rig lives in the World (w.cams) beside the tables, never in them: the tables walker doesn't visit it, so it's in no
// snapshot and no digest, unless a camera says `read`. It reads its targets and its `when`s through that walker, after the
// tick's rules, so no rule reads a camera. Doubles, + - * / sqrt and the engine's dsin and dcos: the TS build's game.ts runs
// the same lines and gets the same bits.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include "molten.hpp"

namespace molten_camera {

)CPP";

const char* kCppMath = R"CPP(
// One camera's view: its eye, the point it looks at, which way is up, its vertical fov in degrees (0 is orthographic), and
// the height an orthographic view shows.
struct Frame {
  double eye[3] = {0, 0, 0}, look[3] = {0, 0, 0}, up[3] = {0, 1, 0};
  double fov = 60, size = 0;
};
// One camera's own: the point it follows (smoothed, kept to its dead zone and bounds), when it last went live, its frame.
struct Cam {
  bool seen = false;
  double look[3] = {0, 0, 0};
  int64_t since = 0;
  Frame f;
};
struct Was {
  Cam cams[kCount];
  int live = -1, from = -1;
  int64_t blend_at = 0;
};
// The rig: each camera, which is live, the one it blends from and since when, and what's seen. `was` is the rig before this
// tick's update, so working the same tick out again (a tuned param, previewed) never steps the smoothing twice.
struct Rig {
  int64_t at = -1;
  int live = -1, from = -1;
  int64_t blend_at = 0;
  Cam cams[kCount];
  Frame out;
  Was was;
  // The cameras the game reads (`read`), as the table `camera` the walker visits: a row each, so they're in the digest.
  size_t read_count = 0;
  std::vector<std::string> read_name;
  std::vector<double> read[8];
};

inline double rad(double d) { return d * 0.017453292519943295; }
inline double clamp01(double u) { return u < 0 ? 0 : (u > 1 ? 1 : u); }
inline double ease(int e, double u) {
  if (e == 1) return u * u;
  if (e == 2) return u * (2 - u);
  if (e == 3) return u * u * (3 - 2 * u);
  return u;
}
inline uint32_t mix(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}
// Shake: -1 to 1, from the seed, the tick and the axis. The same on replay, and in TS.
inline double noise(double seed, int64_t tick, uint32_t i) {
  const uint32_t s = uint32_t(int64_t(seed));
  return double(mix(s * 0x9e3779b9u + uint32_t(tick) * 0x85ebca6bu + i * 0xc2b2ae35u)) / 4294967295.0 * 2.0 - 1.0;
}
inline void lerp3(const double a[3], const double b[3], double u, double out[3]) {
  for (int k = 0; k < 3; k += 1) out[k] = a[k] + (b[k] - a[k]) * u;
}
inline void blend(const Frame& a, const Frame& b, double u, Frame& out) {
  lerp3(a.eye, b.eye, u, out.eye);
  lerp3(a.look, b.look, u, out.look);
  lerp3(a.up, b.up, u, out.up);
  const double l = std::sqrt(out.up[0] * out.up[0] + out.up[1] * out.up[1] + out.up[2] * out.up[2]);
  if (l > 0) out.up[0] = out.up[0] / l, out.up[1] = out.up[1] / l, out.up[2] = out.up[2] / l;
  out.fov = a.fov + (b.fov - a.fov) * u;
  out.size = a.size + (b.size - a.size) * u;
}
// The view matrix, column by column: a right-handed look from the eye to the point, up as near `up` as it can be.
inline void view(const Frame& f, double m[16]) {
  double z[3] = {f.eye[0] - f.look[0], f.eye[1] - f.look[1], f.eye[2] - f.look[2]};
  double zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
  if (zl > 0) z[0] = z[0] / zl, z[1] = z[1] / zl, z[2] = z[2] / zl;
  else z[0] = 0, z[1] = 0, z[2] = 1;
  double x[3] = {f.up[1] * z[2] - f.up[2] * z[1], f.up[2] * z[0] - f.up[0] * z[2], f.up[0] * z[1] - f.up[1] * z[0]};
  double xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
  if (!(xl > 1e-12)) x[0] = z[2], x[1] = 0, x[2] = -z[0], xl = std::sqrt(x[0] * x[0] + x[2] * x[2]);
  if (xl > 0) x[0] = x[0] / xl, x[1] = x[1] / xl, x[2] = x[2] / xl;
  else x[0] = 1, x[1] = 0, x[2] = 0;
  const double y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
  m[0] = x[0], m[1] = y[0], m[2] = z[0], m[3] = 0;
  m[4] = x[1], m[5] = y[1], m[6] = z[1], m[7] = 0;
  m[8] = x[2], m[9] = y[2], m[10] = z[2], m[11] = 0;
  m[12] = -(x[0] * f.eye[0] + x[1] * f.eye[1] + x[2] * f.eye[2]);
  m[13] = -(y[0] * f.eye[0] + y[1] * f.eye[1] + y[2] * f.eye[2]);
  m[14] = -(z[0] * f.eye[0] + z[1] * f.eye[1] + z[2] * f.eye[2]);
  m[15] = 1;
}
// The point a camera follows: toward g, past its dead zone, `lag` ticks behind, inside its bounds. Plane axes a and b.
inline void track(Cam& c, const double* p, const double g[3], int a, int b) {
  if (!c.seen) {
    for (int k = 0; k < 3; k += 1) c.look[k] = g[k];
    c.seen = true;
  } else {
    double goal[3] = {g[0], g[1], g[2]};
    const double dead[2] = {p[P_dead_x], p[P_dead_y]};
    const int axes[2] = {a, b};
    for (int i = 0; i < 2; i += 1) {
      const int k = axes[i];
      const double d = g[k] - c.look[k];
      goal[k] = d > dead[i] ? g[k] - dead[i] : (d < -dead[i] ? g[k] + dead[i] : c.look[k]);
    }
    const double lag = p[P_lag] > 0 ? p[P_lag] : 0;
    for (int k = 0; k < 3; k += 1) c.look[k] = c.look[k] + (goal[k] - c.look[k]) / (lag + 1);
  }
  if (p[P_max_x] > p[P_min_x]) c.look[a] = c.look[a] < p[P_min_x] ? p[P_min_x] : (c.look[a] > p[P_max_x] ? p[P_max_x] : c.look[a]);
  if (p[P_max_y] > p[P_min_y]) c.look[b] = c.look[b] < p[P_min_y] ? p[P_min_y] : (c.look[b] > p[P_max_y] ? p[P_max_y] : c.look[b]);
}
// An eye at `distance` from the point, turned by yaw (about +y) and pitch.
inline void around(const double at[3], double distance, double yaw, double pitch, double eye[3]) {
  const double a = rad(yaw), e = rad(pitch);
  const double ce = mol::dcos(e);
  eye[0] = at[0] + distance * (ce * mol::dsin(a));
  eye[1] = at[1] + distance * mol::dsin(e);
  eye[2] = at[2] + distance * (ce * mol::dcos(a));
}
// The path's point nearest p (rail).
inline void nearest(const std::vector<double>& path, const double p[3], double out[3]) {
  out[0] = path[0], out[1] = path[1], out[2] = path[2];
  double best = -1;
  const size_t n = path.size() / 3;
  for (size_t i = 0; i + 1 < n || (n == 1 && i == 0); i += 1) {
    const double* A = &path[i * 3];
    const double* B = n == 1 ? A : &path[i * 3 + 3];
    const double d[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]};
    const double dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    double t = dd > 0 ? ((p[0] - A[0]) * d[0] + (p[1] - A[1]) * d[1] + (p[2] - A[2]) * d[2]) / dd : 0;
    t = clamp01(t);
    const double q[3] = {A[0] + d[0] * t, A[1] + d[1] * t, A[2] + d[2] * t};
    const double e2 = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
    if (best < 0 || e2 < best) best = e2, out[0] = q[0], out[1] = q[1], out[2] = q[2];
    if (n == 1) break;
  }
}
// The point a fraction u along the path, by length (cinematic).
inline void along(const std::vector<double>& path, double u, double out[3]) {
  const size_t n = path.size() / 3;
  out[0] = path[0], out[1] = path[1], out[2] = path[2];
  double total = 0;
  for (size_t i = 0; i + 1 < n; i += 1) {
    const double* A = &path[i * 3];
    const double* B = &path[i * 3 + 3];
    total = total + std::sqrt((B[0] - A[0]) * (B[0] - A[0]) + (B[1] - A[1]) * (B[1] - A[1]) + (B[2] - A[2]) * (B[2] - A[2]));
  }
  double left = total * u;
  for (size_t i = 0; i + 1 < n; i += 1) {
    const double* A = &path[i * 3];
    const double* B = &path[i * 3 + 3];
    const double len = std::sqrt((B[0] - A[0]) * (B[0] - A[0]) + (B[1] - A[1]) * (B[1] - A[1]) + (B[2] - A[2]) * (B[2] - A[2]));
    if (left <= len || i + 2 == n) {
      const double t = len > 0 ? clamp01(left / len) : 0;
      out[0] = A[0] + (B[0] - A[0]) * t, out[1] = A[1] + (B[1] - A[1]) * t, out[2] = A[2] + (B[2] - A[2]) * t;
      return;
    }
    left = left - len;
  }
}

// One camera's frame this tick. t is its target: found, x, y, z, yaw.
inline void frame_of(int i, Cam& c, const double t[5], int64_t now) {
  const double* p = params[i];
  const double tick = double(now);
  Frame& f = c.f;
  const bool flat = kFlat[i] != 0;
  double g[3];
  if (t[0] != 0) g[0] = t[1] + p[P_offset_x], g[1] = t[2] + p[P_offset_y], g[2] = t[3] + p[P_offset_z];
  else if (c.seen) g[0] = c.look[0], g[1] = c.look[1], g[2] = c.look[2];
  else g[0] = p[P_offset_x], g[1] = p[P_offset_y], g[2] = p[P_offset_z];
  track(c, p, g, 0, flat ? 1 : 2);
  const double heading = t[0] != 0 && kYaw[i] != 0 ? t[4] : p[P_yaw];
  f.up[0] = 0, f.up[1] = 1, f.up[2] = 0;
  for (int k = 0; k < 3; k += 1) f.look[k] = c.look[k];
  (void)heading;
  (void)tick;
  switch (kKind[i]) {
)CPP";

const char* kCppTail = R"CPP(    default:
      break;
  }
  if (p[P_shake] != 0) {
    for (uint32_t k = 0; k < 3; k += 1) {
      const double n = p[P_shake] * noise(p[P_shake_seed], now, k);
      f.eye[k] = f.eye[k] + n;
      f.look[k] = f.look[k] + n;
    }
  }
  f.fov = p[P_fov];
  f.size = p[P_size];
}

}  // namespace molten_camera
)CPP";

std::string cpp_case(const std::string& kind) {
  if (kind == "follow") return "    case 0:  // follow: over the point, looking down -z at the x-y plane.\n      f.eye[0] = c.look[0], f.eye[1] = c.look[1], f.eye[2] = c.look[2] + p[P_distance];\n      break;\n";
  if (kind == "orbit")
    return "    case 1: {  // orbit: round the point, spin degrees a tick.\n      const double at[3] = {c.look[0], c.look[1] + p[P_height], c.look[2]};\n"
           "      around(at, p[P_distance], p[P_yaw] + p[P_spin] * tick, p[P_pitch], f.eye);\n      f.look[1] = at[1];\n      break;\n    }\n";
  if (kind == "first_person")
    return "    case 2: {  // first_person: from the point, at height, along its heading.\n      f.eye[0] = c.look[0], f.eye[1] = c.look[1] + p[P_height], f.eye[2] = c.look[2];\n"
           "      double ahead[3];\n      around(f.eye, 1, heading, p[P_pitch], ahead);\n      f.look[0] = ahead[0], f.look[1] = ahead[1], f.look[2] = ahead[2];\n      break;\n    }\n";
  if (kind == "third_person")
    return "    case 3: {  // third_person: behind the point's heading, above it.\n      const double at[3] = {c.look[0], c.look[1] + p[P_height], c.look[2]};\n"
           "      around(at, p[P_distance], heading + 180, p[P_pitch], f.eye);\n      f.look[1] = at[1];\n      break;\n    }\n";
  if (kind == "top_down")
    return "    case 4: {  // top_down: above the x-y plane, tilted by pitch (90 is straight down).\n      const double e = rad(p[P_pitch]);\n"
           "      f.eye[0] = c.look[0], f.eye[1] = c.look[1] - p[P_distance] * mol::dcos(e), f.eye[2] = c.look[2] + p[P_distance] * mol::dsin(e);\n      break;\n    }\n";
  if (kind == "side_scroller")
    return "    case 5:  // side_scroller: follow, its height held at y when lock_y is on.\n      if (p[P_lock_y] != 0) c.look[1] = p[P_y], f.look[1] = p[P_y];\n"
           "      f.eye[0] = c.look[0], f.eye[1] = c.look[1], f.eye[2] = c.look[2] + p[P_distance];\n      break;\n";
  if (kind == "iso") return "    case 6:  // iso: a fixed turn and pitch, orthographic.\n      around(c.look, p[P_distance], p[P_yaw], p[P_pitch], f.eye);\n      break;\n";
  if (kind == "rts") return "    case 7:  // rts: high and pitched, a fixed turn.\n      around(c.look, p[P_distance], p[P_yaw], p[P_pitch], f.eye);\n      break;\n";
  if (kind == "rail") return "    case 8:  // rail: on the path, as near the point as it gets.\n      nearest(paths[i], c.look, f.eye);\n      break;\n";
  return "    case 9: {  // cinematic: along the path over `ticks` from when it went live, at the point or the path's end.\n"
         "      const double u = ease(3, clamp01(p[P_ticks] > 0 ? double(now - c.since) / p[P_ticks] : 1));\n      along(paths[i], u, f.eye);\n"
         "      if (t[0] == 0 && kTarget[i] == 0) {\n        const size_t n = paths[i].size();\n        f.look[0] = paths[i][n - 3], f.look[1] = paths[i][n - 2], f.look[2] = paths[i][n - 1];\n      }\n      break;\n    }\n";
}

// --- TS ---

const char* kTsMath = R"TS(
// --- Cameras (M16): the same rig as molten_camera.hpp, line for line, so the two give the same bits. ---
function cams$frame() { return { eye: [0, 0, 0], look: [0, 0, 0], up: [0, 1, 0], fov: 60, size: 0 } }
function cams$cam() { return { seen: false, look: [0, 0, 0], since: 0n, f: cams$frame() } }
function cams$rig() {
  const cams = [], was = []
  for (let i = 0; i < cams$count; i += 1) cams.push(cams$cam()), was.push(cams$cam())
  return { at: -1n, live: -1, from: -1, blend_at: 0n, cams, out: cams$frame(), was: { cams: was, live: -1, from: -1, blend_at: 0n } }
}
const cams$rad = (d) => d * 0.017453292519943295
const cams$clamp01 = (u) => (u < 0 ? 0 : (u > 1 ? 1 : u))
function cams$ease(e, u) {
  if (e === 1) return u * u
  if (e === 2) return u * (2 - u)
  if (e === 3) return u * u * (3 - 2 * u)
  return u
}
function cams$mix(x) {
  x ^= x >>> 16
  x = Math.imul(x, 0x7feb352d)
  x ^= x >>> 15
  x = Math.imul(x, 0x846ca68b)
  x ^= x >>> 16
  return x >>> 0
}
function cams$noise(seed, tick, i) {
  const s = Math.trunc(seed) >>> 0
  const t = Number(BigInt.asUintN(32, tick))
  return cams$mix((Math.imul(s, 0x9e3779b9) + Math.imul(t, 0x85ebca6b) + Math.imul(i, 0xc2b2ae35)) | 0) / 4294967295.0 * 2.0 - 1.0
}
function cams$lerp3(a, b, u, out) {
  for (let k = 0; k < 3; k += 1) out[k] = a[k] + (b[k] - a[k]) * u
}
function cams$blend(a, b, u, out) {
  cams$lerp3(a.eye, b.eye, u, out.eye)
  cams$lerp3(a.look, b.look, u, out.look)
  cams$lerp3(a.up, b.up, u, out.up)
  const l = Math.sqrt(out.up[0] * out.up[0] + out.up[1] * out.up[1] + out.up[2] * out.up[2])
  if (l > 0) out.up[0] = out.up[0] / l, out.up[1] = out.up[1] / l, out.up[2] = out.up[2] / l
  out.fov = a.fov + (b.fov - a.fov) * u
  out.size = a.size + (b.size - a.size) * u
}
function cams$view(f) {
  const m = new Array(16)
  const z = [f.eye[0] - f.look[0], f.eye[1] - f.look[1], f.eye[2] - f.look[2]]
  const zl = Math.sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2])
  if (zl > 0) z[0] = z[0] / zl, z[1] = z[1] / zl, z[2] = z[2] / zl
  else z[0] = 0, z[1] = 0, z[2] = 1
  const x = [f.up[1] * z[2] - f.up[2] * z[1], f.up[2] * z[0] - f.up[0] * z[2], f.up[0] * z[1] - f.up[1] * z[0]]
  let xl = Math.sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2])
  if (!(xl > 1e-12)) x[0] = z[2], x[1] = 0, x[2] = -z[0], xl = Math.sqrt(x[0] * x[0] + x[2] * x[2])
  if (xl > 0) x[0] = x[0] / xl, x[1] = x[1] / xl, x[2] = x[2] / xl
  else x[0] = 1, x[1] = 0, x[2] = 0
  const y = [z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]]
  m[0] = x[0], m[1] = y[0], m[2] = z[0], m[3] = 0
  m[4] = x[1], m[5] = y[1], m[6] = z[1], m[7] = 0
  m[8] = x[2], m[9] = y[2], m[10] = z[2], m[11] = 0
  m[12] = -(x[0] * f.eye[0] + x[1] * f.eye[1] + x[2] * f.eye[2])
  m[13] = -(y[0] * f.eye[0] + y[1] * f.eye[1] + y[2] * f.eye[2])
  m[14] = -(z[0] * f.eye[0] + z[1] * f.eye[1] + z[2] * f.eye[2])
  m[15] = 1
  return m
}
function cams$track(c, p, g, a, b) {
  if (!c.seen) {
    for (let k = 0; k < 3; k += 1) c.look[k] = g[k]
    c.seen = true
  } else {
    const goal = [g[0], g[1], g[2]]
    const dead = [p[cams$P_dead_x], p[cams$P_dead_y]]
    const axes = [a, b]
    for (let i = 0; i < 2; i += 1) {
      const k = axes[i]
      const d = g[k] - c.look[k]
      goal[k] = d > dead[i] ? g[k] - dead[i] : (d < -dead[i] ? g[k] + dead[i] : c.look[k])
    }
    const lag = p[cams$P_lag] > 0 ? p[cams$P_lag] : 0
    for (let k = 0; k < 3; k += 1) c.look[k] = c.look[k] + (goal[k] - c.look[k]) / (lag + 1)
  }
  if (p[cams$P_max_x] > p[cams$P_min_x]) c.look[a] = c.look[a] < p[cams$P_min_x] ? p[cams$P_min_x] : (c.look[a] > p[cams$P_max_x] ? p[cams$P_max_x] : c.look[a])
  if (p[cams$P_max_y] > p[cams$P_min_y]) c.look[b] = c.look[b] < p[cams$P_min_y] ? p[cams$P_min_y] : (c.look[b] > p[cams$P_max_y] ? p[cams$P_max_y] : c.look[b])
}
function cams$around(at, distance, yaw, pitch, eye) {
  const a = cams$rad(yaw), e = cams$rad(pitch)
  const ce = M.dcos(e)
  eye[0] = at[0] + distance * (ce * M.dsin(a))
  eye[1] = at[1] + distance * M.dsin(e)
  eye[2] = at[2] + distance * (ce * M.dcos(a))
}
function cams$nearest(path, p, out) {
  out[0] = path[0], out[1] = path[1], out[2] = path[2]
  let best = -1
  const n = path.length / 3
  for (let i = 0; i + 1 < n || (n === 1 && i === 0); i += 1) {
    const A = i * 3, B = n === 1 ? A : i * 3 + 3
    const d = [path[B] - path[A], path[B + 1] - path[A + 1], path[B + 2] - path[A + 2]]
    const dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2]
    let t = dd > 0 ? ((p[0] - path[A]) * d[0] + (p[1] - path[A + 1]) * d[1] + (p[2] - path[A + 2]) * d[2]) / dd : 0
    t = cams$clamp01(t)
    const q = [path[A] + d[0] * t, path[A + 1] + d[1] * t, path[A + 2] + d[2] * t]
    const e2 = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2])
    if (best < 0 || e2 < best) best = e2, out[0] = q[0], out[1] = q[1], out[2] = q[2]
    if (n === 1) break
  }
}
function cams$along(path, u, out) {
  const n = path.length / 3
  out[0] = path[0], out[1] = path[1], out[2] = path[2]
  let total = 0
  for (let i = 0; i + 1 < n; i += 1) {
    const A = i * 3, B = i * 3 + 3
    total = total + Math.sqrt((path[B] - path[A]) * (path[B] - path[A]) + (path[B + 1] - path[A + 1]) * (path[B + 1] - path[A + 1]) + (path[B + 2] - path[A + 2]) * (path[B + 2] - path[A + 2]))
  }
  let left = total * u
  for (let i = 0; i + 1 < n; i += 1) {
    const A = i * 3, B = i * 3 + 3
    const len = Math.sqrt((path[B] - path[A]) * (path[B] - path[A]) + (path[B + 1] - path[A + 1]) * (path[B + 1] - path[A + 1]) + (path[B + 2] - path[A + 2]) * (path[B + 2] - path[A + 2]))
    if (left <= len || i + 2 === n) {
      const t = len > 0 ? cams$clamp01(left / len) : 0
      out[0] = path[A] + (path[B] - path[A]) * t, out[1] = path[A + 1] + (path[B + 1] - path[A + 1]) * t, out[2] = path[A + 2] + (path[B + 2] - path[A + 2]) * t
      return
    }
    left = left - len
  }
}
function cams$frame_of(i, c, t, now) {
  const p = cams$params[i]
  const tick = Number(now)
  const f = c.f
  const flat = cams$flat[i] !== 0
  const g = [0, 0, 0]
  if (t[0] !== 0) g[0] = t[1] + p[cams$P_offset_x], g[1] = t[2] + p[cams$P_offset_y], g[2] = t[3] + p[cams$P_offset_z]
  else if (c.seen) g[0] = c.look[0], g[1] = c.look[1], g[2] = c.look[2]
  else g[0] = p[cams$P_offset_x], g[1] = p[cams$P_offset_y], g[2] = p[cams$P_offset_z]
  cams$track(c, p, g, 0, flat ? 1 : 2)
  const heading = t[0] !== 0 && cams$yaw[i] !== 0 ? t[4] : p[cams$P_yaw]
  f.up[0] = 0, f.up[1] = 1, f.up[2] = 0
  for (let k = 0; k < 3; k += 1) f.look[k] = c.look[k]
  switch (cams$kind[i]) {
)TS";

const char* kTsTail = R"TS(    default:
      break
  }
  if (p[cams$P_shake] !== 0) {
    for (let k = 0; k < 3; k += 1) {
      const n = p[cams$P_shake] * cams$noise(p[cams$P_shake_seed], now, k)
      f.eye[k] = f.eye[k] + n
      f.look[k] = f.look[k] + n
    }
  }
  f.fov = p[cams$P_fov]
  f.size = p[cams$P_size]
}
)TS";

std::string ts_case(const std::string& kind) {
  if (kind == "follow") return "    case 0:\n      f.eye[0] = c.look[0], f.eye[1] = c.look[1], f.eye[2] = c.look[2] + p[cams$P_distance]\n      break\n";
  if (kind == "orbit")
    return "    case 1: {\n      const at = [c.look[0], c.look[1] + p[cams$P_height], c.look[2]]\n"
           "      cams$around(at, p[cams$P_distance], p[cams$P_yaw] + p[cams$P_spin] * tick, p[cams$P_pitch], f.eye)\n      f.look[1] = at[1]\n      break\n    }\n";
  if (kind == "first_person")
    return "    case 2: {\n      f.eye[0] = c.look[0], f.eye[1] = c.look[1] + p[cams$P_height], f.eye[2] = c.look[2]\n"
           "      const ahead = [0, 0, 0]\n      cams$around(f.eye, 1, heading, p[cams$P_pitch], ahead)\n      f.look[0] = ahead[0], f.look[1] = ahead[1], f.look[2] = ahead[2]\n      break\n    }\n";
  if (kind == "third_person")
    return "    case 3: {\n      const at = [c.look[0], c.look[1] + p[cams$P_height], c.look[2]]\n"
           "      cams$around(at, p[cams$P_distance], heading + 180, p[cams$P_pitch], f.eye)\n      f.look[1] = at[1]\n      break\n    }\n";
  if (kind == "top_down")
    return "    case 4: {\n      const e = cams$rad(p[cams$P_pitch])\n"
           "      f.eye[0] = c.look[0], f.eye[1] = c.look[1] - p[cams$P_distance] * M.dcos(e), f.eye[2] = c.look[2] + p[cams$P_distance] * M.dsin(e)\n      break\n    }\n";
  if (kind == "side_scroller")
    return "    case 5:\n      if (p[cams$P_lock_y] !== 0) c.look[1] = p[cams$P_y], f.look[1] = p[cams$P_y]\n"
           "      f.eye[0] = c.look[0], f.eye[1] = c.look[1], f.eye[2] = c.look[2] + p[cams$P_distance]\n      break\n";
  if (kind == "iso") return "    case 6:\n      cams$around(c.look, p[cams$P_distance], p[cams$P_yaw], p[cams$P_pitch], f.eye)\n      break\n";
  if (kind == "rts") return "    case 7:\n      cams$around(c.look, p[cams$P_distance], p[cams$P_yaw], p[cams$P_pitch], f.eye)\n      break\n";
  if (kind == "rail") return "    case 8:\n      cams$nearest(cams$paths[i], c.look, f.eye)\n      break\n";
  return "    case 9: {\n      const u = cams$ease(3, cams$clamp01(p[cams$P_ticks] > 0 ? Number(now - c.since) / p[cams$P_ticks] : 1))\n      cams$along(cams$paths[i], u, f.eye)\n"
         "      if (t[0] === 0 && cams$targeted[i] === 0) {\n        const n = cams$paths[i].length\n        f.look[0] = cams$paths[i][n - 3], f.look[1] = cams$paths[i][n - 2], f.look[2] = cams$paths[i][n - 1]\n      }\n      break\n    }\n";
}

// What the tick reads, for both: the tables and columns, and which camera takes which.
struct Wants {
  struct Col {
    std::string table, module, column;
  };
  std::vector<Col> cols;
  int col(const std::string& t, const std::string& m, const std::string& c) {
    for (size_t i = 0; i < cols.size(); i += 1) {
      if (cols[i].table == t && cols[i].module == m && cols[i].column == c) return int(i);
    }
    cols.push_back({t, m, c});
    return int(cols.size()) - 1;
  }
};

}  // namespace

std::string camera_cpp(const CameraPlan& plan) {
  if (!plan.any()) return "";
  const size_t n = plan.cams.size();
  std::string out = kCppHead;
  out += "inline constexpr int kCount = " + std::to_string(n) + ";\n" + slot_consts(false);
  out += "inline constexpr int kSlots = " + std::to_string(slots().size()) + ";\n";
  out += "inline constexpr const char* kSlotNames[kSlots] = {";
  for (size_t i = 0; i < slots().size(); i += 1) out += (i > 0 ? ", " : "") + json_string(slots()[i]);
  out += "};\n";
  out += "inline constexpr const char* kNames[kCount] = {";
  for (size_t i = 0; i < n; i += 1) out += (i > 0 ? ", " : "") + json_string(plan.cams[i].name);
  out += "};\n";
  out += "inline constexpr int kKind[kCount] = {" + int_row(plan, [](const CamPlan& c) { return c.kind_id; }) + "};\n";
  out += "inline constexpr int kFlat[kCount] = {" + int_row(plan, [](const CamPlan& c) { return int(c.flat); }) + "};\n";
  out += "inline constexpr int kYaw[kCount] = {" + int_row(plan, [](const CamPlan& c) { return int(!c.yaw.empty()); }) + "};\n";
  out += "inline constexpr int kTarget[kCount] = {" + int_row(plan, [](const CamPlan& c) { return int(!c.table.empty()); }) + "};\n";
  out += "inline constexpr int kBlend[kCount] = {" + int_row(plan, [](const CamPlan& c) { return c.blend; }) + "};\n";
  out += "inline constexpr int kEase[kCount] = {" + int_row(plan, [](const CamPlan& c) { return ease_id(c.ease); }) + "};\n";
  out += "inline constexpr int kRead[kCount] = {" + int_row(plan, [](const CamPlan& c) { return int(c.read); }) + "};\n";
  out += "// Each camera's params, by slot: the source's, until the editor's `cam set` tunes one. kSource keeps the source's.\n";
  out += "inline constexpr double kSource[kCount][kSlots] = {\n" + param_rows(plan, false) + "};\n";
  out += "inline double params[kCount][kSlots] = {\n" + param_rows(plan, false) + "};\n";
  out += "inline std::vector<double> paths[kCount] = {\n" + path_rows(plan, false) + "};\n";
  out += kCppMath;
  for (const CamKind& k : camera_kinds()) {
    if (uses(plan, k.name)) out += cpp_case(k.name);
  }
  out += kCppTail;
  return out;
}

namespace {

// The walker glue, after molten_game.hpp: each `when`, the reader, and the tick.
std::string tick_cpp(const CameraPlan& plan) {
  Wants wants;
  std::vector<std::vector<int>> targets(plan.cams.size());  // key, x, y, z, yaw (or at), -1 for none
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    const CamPlan& c = plan.cams[i];
    if (c.table.empty()) continue;
    targets[i] = {c.keyed ? wants.col(c.table, c.module, c.key_column) : -1, c.at.empty() ? wants.col(c.table, c.module, c.x) : wants.col(c.table, c.module, c.at),
                  c.at.empty() ? wants.col(c.table, c.module, c.y) : -1, c.at.empty() && !c.z.empty() ? wants.col(c.table, c.module, c.z) : -1, c.yaw.empty() ? -1 : wants.col(c.table, c.module, c.yaw)};
  }
  std::vector<int> values;
  for (const CamValue& v : plan.values) values.push_back(wants.col(v.table, v.module, v.column));
  std::string out = "\nnamespace molten_camera {\n\n// What the tick reads: each column a target or a `when` needs, as doubles, row by row.\nstruct Reader {\n";
  out += "  static constexpr int kCols = " + std::to_string(wants.cols.size()) + ";\n";
  out += "  struct Want {\n    const char *table, *module, *column;\n  };\n  static constexpr Want kWants[kCols > 0 ? kCols : 1] = {";
  for (size_t i = 0; i < wants.cols.size(); i += 1) out += std::string(i > 0 ? ", " : "") + "{" + json_string(wants.cols[i].table) + ", " + json_string(wants.cols[i].module) + ", " + json_string(wants.cols[i].column) + "}";
  if (wants.cols.empty()) out += "{\"\", \"\", \"\"}";
  out += "};\n  std::vector<double> cols[kCols > 0 ? kCols : 1][3];\n  bool has[kCols > 0 ? kCols : 1] = {};\n  const char *table_ = \"\", *module_ = \"\";\n  size_t count_ = 0;\n";
  out += R"CPP(  void table(const char* name, const char* module, size_t count) { table_ = name, module_ = module, count_ = count; }
  template <class T> static bool number(const T& x, double& out) {
    if constexpr (std::is_same_v<T, bool>) {
      out = x ? 1 : 0;
      return true;
    } else if constexpr (std::is_enum_v<T>) {
      out = double(static_cast<std::underlying_type_t<T>>(x));
      return true;
    } else if constexpr (std::is_arithmetic_v<T>) {
      out = double(x);
      return true;
    } else {
      return false;
    }
  }
  template <class C> void column(const char* name, const C& c) {
    std::string shown = name;
    if (!shown.empty() && shown.back() == '_') shown.pop_back();
    for (int i = 0; i < kCols; i += 1) {
      const Want& w = kWants[i];
      if (shown != w.column || std::string(table_) != w.table || std::string(module_) != w.module) continue;
      for (int k = 0; k < 3; k += 1) cols[i][k].assign(count_, 0);
      has[i] = true;
      for (size_t r = 0; r < count_ && r < c.size(); r += 1) {
        typename C::value_type x = c[r];
        if constexpr (requires { x.x; x.y; x.z; }) {
          cols[i][0][r] = double(x.x), cols[i][1][r] = double(x.y), cols[i][2][r] = double(x.z);
        } else if (!number(x, cols[i][0][r])) {
          has[i] = false;
        }
      }
    }
  }
  double at(int col, size_t row, int part = 0) const { return col >= 0 && has[col] && row < cols[col][part].size() ? cols[col][part][row] : 0; }
  size_t rows(int col) const { return col >= 0 && has[col] ? cols[col][0].size() : 0; }
  // A camera's target: found, x, y, z, yaw. `key` is its key column (-1: the first row), `at` 1 when x is a Vec3 column.
  void target(int key, double want, int x, int y, int z, int yaw, int at3, double t[5]) const {
    t[0] = 0, t[1] = 0, t[2] = 0, t[3] = 0, t[4] = 0;
    size_t row = 0;
    if (key >= 0) {
      size_t r = 0;
      while (r < rows(key) && at(key, r) != want) r += 1;
      if (r == rows(key)) return;
      row = r;
    }
    if (row >= rows(x)) return;
    t[0] = 1;
    if (at3 != 0) {
      t[1] = at(x, row, 0), t[2] = at(x, row, 1), t[3] = at(x, row, 2);
    } else {
      t[1] = at(x, row), t[2] = at(y, row), t[3] = z >= 0 ? at(z, row) : 0;
    }
    t[4] = yaw >= 0 ? at(yaw, row) : 0;
  }
};

)CPP";
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    if (plan.cams[i].when_cpp.empty()) continue;
    out += "// camera " + plan.cams[i].name + " when " + plan.cams[i].when_text + "\ninline bool when_" + std::to_string(i) + "(const double* v, double tick) {\n  (void)v;\n  (void)tick;\n  const double x = double(" + plan.cams[i].when_cpp + ");\n  return x == x && x != 0;\n}\n";
  }
  out += "\n// Once a tick, after its rules (and at tick 0, after begin): which camera is live, each camera's frame, and what's seen.\n";
  out += "// `again` works this tick out again from the rig as it was before it, for a param tuned while paused.\n";
  out += "inline void tick(molten_world::World& w, bool again = false) {\n  Rig& rig = w.cams;\n  if (rig.at == w.tick && !again) return;\n";
  out += "  if (rig.at == w.tick) {\n    for (int i = 0; i < kCount; i += 1) rig.cams[i] = rig.was.cams[i];\n    rig.live = rig.was.live, rig.from = rig.was.from, rig.blend_at = rig.was.blend_at;\n  } else {\n";
  out += "    for (int i = 0; i < kCount; i += 1) rig.was.cams[i] = rig.cams[i];\n    rig.was.live = rig.live, rig.was.from = rig.from, rig.was.blend_at = rig.blend_at;\n  }\n";
  out += "  rig.at = w.tick;\n  Reader r;\n  molten_game::tables(w, r);\n  const double tick = double(w.tick);\n  (void)tick;\n";
  out += "  double v[" + std::to_string(std::max<size_t>(1, values.size())) + "] = {};\n";
  for (size_t i = 0; i < values.size(); i += 1) out += "  v[" + std::to_string(i) + "] = r.at(" + std::to_string(values[i]) + ", 0);\n";
  out += "  int live = -1;\n";
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    out += plan.cams[i].when_cpp.empty() ? "  live = " + std::to_string(i) + ";\n" : "  if (when_" + std::to_string(i) + "(v, tick)) live = " + std::to_string(i) + ";\n";
  }
  out += "  if (live < 0) live = 0;\n  if (live != rig.live) {\n    if (rig.live >= 0 && kBlend[live] > 0) rig.from = rig.live, rig.blend_at = w.tick;\n    else rig.from = -1;\n";
  out += "    rig.live = live;\n    rig.cams[live].since = w.tick;\n  }\n  double t[5];\n";
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    const auto& tg = targets[i];
    if (tg.empty()) out += "  t[0] = 0, t[1] = 0, t[2] = 0, t[3] = 0, t[4] = 0;\n";
    else out += "  r.target(" + std::to_string(tg[0]) + ", " + num(plan.cams[i].key) + ", " + std::to_string(tg[1]) + ", " + std::to_string(tg[2]) + ", " + std::to_string(tg[3]) + ", " + std::to_string(tg[4]) + ", " + (plan.cams[i].at.empty() ? "0" : "1") + ", t);\n";
    out += "  frame_of(" + std::to_string(i) + ", rig.cams[" + std::to_string(i) + "], t, w.tick);\n";
  }
  out += "  rig.out = rig.cams[live].f;\n  if (rig.from >= 0) {\n    const double u = double(w.tick - rig.blend_at) / double(kBlend[live]);\n";
  out += "    if (u >= 1) rig.from = -1;\n    else blend(rig.cams[rig.from].f, rig.cams[live].f, ease(kEase[live], u), rig.out);\n  }\n";
  if (plan.reads()) {
    out += "  // The cameras the game reads: their frames, as the table `camera`.\n  rig.read_count = 0, rig.read_name.clear();\n  for (auto& c : rig.read) c.clear();\n";
    out += "  for (int i = 0; i < kCount; i += 1) {\n    if (kRead[i] == 0) continue;\n    const Frame& f = rig.cams[i].f;\n    rig.read_count += 1, rig.read_name.push_back(kNames[i]);\n";
    out += "    const double all[8] = {f.eye[0], f.eye[1], f.eye[2], f.look[0], f.look[1], f.look[2], f.fov, f.size};\n    for (int k = 0; k < 8; k += 1) rig.read[k].push_back(all[k]);\n  }\n";
  }
  out += "}\n\n}  // namespace molten_camera\n";
  return out;
}

std::string ts_tables_glue(const CameraPlan& plan) {
  // The same reads as the C++ Reader, from game.tables.
  std::string out = R"TS(function cams$num(x) {
  if (typeof x === 'bigint') return Number(x)
  if (typeof x === 'boolean') return x ? 1 : 0
  if (typeof x === 'number') return x
  return null
}
// A column of a table, as doubles (three for a Vec3 column), or null.
function cams$col(w, table, module, column) {
  for (const [name, mod, member, columns] of tables) {
    if (name !== table || mod !== module) continue
    const t = w[member]
    for (const [shown, key] of columns) {
      const s = shown.endsWith('_') ? shown.slice(0, -1) : shown
      if (s !== column) continue
      const c = t[key], out = [[], [], []]
      for (let r = 0; r < t.count && r < c.length; r += 1) {
        const x = c[r]
        if (x !== null && typeof x === 'object' && 'x' in x && 'y' in x && 'z' in x) {
          out[0].push(Number(x.x)), out[1].push(Number(x.y)), out[2].push(Number(x.z))
          continue
        }
        const v = cams$num(x)
        if (v === null) return null
        out[0].push(v), out[1].push(0), out[2].push(0)
      }
      return out
    }
  }
  return null
}
function cams$at(cols, col, row, part = 0) { return col >= 0 && cols[col] !== null && row < cols[col][part].length ? cols[col][part][row] : 0 }
function cams$rows(cols, col) { return col >= 0 && cols[col] !== null ? cols[col][0].length : 0 }
function cams$target(cols, key, want, x, y, z, yaw, at3) {
  const t = [0, 0, 0, 0, 0]
  let row = 0
  if (key >= 0) {
    let r = 0
    while (r < cams$rows(cols, key) && cams$at(cols, key, r) !== want) r += 1
    if (r === cams$rows(cols, key)) return t
    row = r
  }
  if (row >= cams$rows(cols, x)) return t
  t[0] = 1
  if (at3 !== 0) t[1] = cams$at(cols, x, row, 0), t[2] = cams$at(cols, x, row, 1), t[3] = cams$at(cols, x, row, 2)
  else t[1] = cams$at(cols, x, row), t[2] = cams$at(cols, y, row), t[3] = z >= 0 ? cams$at(cols, z, row) : 0
  t[4] = yaw >= 0 ? cams$at(cols, yaw, row) : 0
  return t
}
)TS";
  Wants wants;
  std::vector<std::vector<int>> targets(plan.cams.size());
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    const CamPlan& c = plan.cams[i];
    if (c.table.empty()) continue;
    targets[i] = {c.keyed ? wants.col(c.table, c.module, c.key_column) : -1, c.at.empty() ? wants.col(c.table, c.module, c.x) : wants.col(c.table, c.module, c.at),
                  c.at.empty() ? wants.col(c.table, c.module, c.y) : -1, c.at.empty() && !c.z.empty() ? wants.col(c.table, c.module, c.z) : -1, c.yaw.empty() ? -1 : wants.col(c.table, c.module, c.yaw)};
  }
  std::vector<int> values;
  for (const CamValue& v : plan.values) values.push_back(wants.col(v.table, v.module, v.column));
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    if (plan.cams[i].when_ts.empty()) continue;
    out += "// camera " + plan.cams[i].name + " when " + plan.cams[i].when_text + "\nfunction cams$when_" + std::to_string(i) + "(v, tick) {\n  const x = +(" + plan.cams[i].when_ts + ")\n  return x === x && x !== 0\n}\n";
  }
  out += "// Once a tick, after its rules (and at tick 0, after begin), as molten_camera::tick.\nfunction cams$tick(w, again = false) {\n  const rig = w.cams$\n  if (rig.at === w.tick && !again) return\n";
  out += "  if (rig.at === w.tick) {\n    for (let i = 0; i < cams$count; i += 1) rig.cams[i] = structuredClone(rig.was.cams[i])\n    rig.live = rig.was.live, rig.from = rig.was.from, rig.blend_at = rig.was.blend_at\n  } else {\n";
  out += "    for (let i = 0; i < cams$count; i += 1) rig.was.cams[i] = structuredClone(rig.cams[i])\n    rig.was.live = rig.live, rig.was.from = rig.from, rig.was.blend_at = rig.blend_at\n  }\n";
  out += "  rig.at = w.tick\n  const cols = [";
  for (size_t i = 0; i < wants.cols.size(); i += 1) out += std::string(i > 0 ? ", " : "") + "cams$col(w, " + json_string(wants.cols[i].table) + ", " + json_string(wants.cols[i].module) + ", " + json_string(wants.cols[i].column) + ")";
  out += "]\n  const tick = Number(w.tick)\n  const v = [";
  for (size_t i = 0; i < values.size(); i += 1) out += std::string(i > 0 ? ", " : "") + "cams$at(cols, " + std::to_string(values[i]) + ", 0)";
  out += "]\n  let live = -1\n";
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    out += plan.cams[i].when_ts.empty() ? "  live = " + std::to_string(i) + "\n" : "  if (cams$when_" + std::to_string(i) + "(v, tick)) live = " + std::to_string(i) + "\n";
  }
  out += "  if (live < 0) live = 0\n  if (live !== rig.live) {\n    if (rig.live >= 0 && cams$blend_ticks[live] > 0) rig.from = rig.live, rig.blend_at = w.tick\n    else rig.from = -1\n";
  out += "    rig.live = live\n    rig.cams[live].since = w.tick\n  }\n  let t\n";
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    const auto& tg = targets[i];
    if (tg.empty()) out += "  t = [0, 0, 0, 0, 0]\n";
    else out += "  t = cams$target(cols, " + std::to_string(tg[0]) + ", " + num(plan.cams[i].key) + ", " + std::to_string(tg[1]) + ", " + std::to_string(tg[2]) + ", " + std::to_string(tg[3]) + ", " + std::to_string(tg[4]) + ", " + (plan.cams[i].at.empty() ? "0" : "1") + ")\n";
    out += "  cams$frame_of(" + std::to_string(i) + ", rig.cams[" + std::to_string(i) + "], t, w.tick)\n";
  }
  out += "  rig.out = structuredClone(rig.cams[live].f)\n  if (rig.from >= 0) {\n    const u = Number(w.tick - rig.blend_at) / cams$blend_ticks[live]\n";
  out += "    if (u >= 1) rig.from = -1\n    else cams$blend(rig.cams[rig.from].f, rig.cams[live].f, cams$ease(cams$eases[live], u), rig.out)\n  }\n";
  if (plan.reads()) {
    out += "  const read = w.cams$read\n  read.count = 0, read.name = []\n  for (const k of cams$read_cols) read[k] = []\n";
    out += "  for (let i = 0; i < cams$count; i += 1) {\n    if (cams$reads[i] === 0) continue\n    const f = rig.cams[i].f\n    read.count += 1, read.name.push(cams$names[i])\n";
    out += "    const all = [f.eye[0], f.eye[1], f.eye[2], f.look[0], f.look[1], f.look[2], f.fov, f.size]\n    cams$read_cols.forEach((k, n) => read[k].push(all[n]))\n  }\n";
  }
  out += "}\n";
  return out;
}

}  // namespace

std::string camera_link_cpp(const CameraPlan& plan);  // Below.

void camera_into_cpp(const CameraPlan& plan, std::string& world, std::string& game_hpp, std::string& run_main) {
  if (!plan.any()) return;
  // World holds the rig.
  const std::string head = "#pragma once\n";
  if (size_t at = world.find(head); at != std::string::npos) world.insert(at + head.size(), "#include \"molten_camera.hpp\"\n");
  if (size_t at = world.find("struct World {\n"); at != std::string::npos) {
    const size_t end = world.find("\n};", at);
    if (end != std::string::npos) world.insert(end + 1, "  molten_camera::Rig cams;  // The cameras (M16): beside the tables, never in them.\n");
  }
  // A camera the game reads is a table the walker visits, last: in snapshots, and in the digest.
  if (plan.reads()) {
    if (size_t at = game_hpp.find("template <class V> inline void tables(World& w, V& v) {"); at != std::string::npos) {
      const size_t end = game_hpp.find("\n}\n", at);
      if (end != std::string::npos) {
        game_hpp.insert(end + 1, "  {\n    auto& t = w.cams;\n    v.table(\"camera\", \"molten\", t.read_count);\n    v.column(\"name\", t.read_name);\n"
                                 "    v.column(\"eye_x\", t.read[0]);\n    v.column(\"eye_y\", t.read[1]);\n    v.column(\"eye_z\", t.read[2]);\n"
                                 "    v.column(\"look_x\", t.read[3]);\n    v.column(\"look_y\", t.read[4]);\n    v.column(\"look_z\", t.read[5]);\n"
                                 "    v.column(\"fov\", t.read[6]);\n    v.column(\"size\", t.read[7]);\n  }\n");
      }
    }
  }
  // The tick, after the walker; run once a tick after the rules, and at tick 0 after begin.
  game_hpp += tick_cpp(plan);
  const auto after = [&](const std::string& what, const std::string& add) {
    if (size_t at = run_main.find(what); at != std::string::npos) run_main.insert(at + what.size(), add);
  };
  after("  molten_world::step(g.w);\n", "  molten_camera::tick(g.w);\n");
  if (size_t at = run_main.find("inline void new_game(Game& g, uint32_t seed) {"); at != std::string::npos) {
    const size_t end = run_main.find("\n}", at);
    if (end != std::string::npos) run_main.insert(end + 1, "  molten_camera::tick(g.w);\n");
  }
}

void camera_into_ts(const CameraPlan& plan, std::string& code) {
  if (!plan.any()) return;
  const size_t n = plan.cams.size();
  std::string ts = kTsMath;
  for (const CamKind& k : camera_kinds()) {
    if (uses(plan, k.name)) ts += ts_case(k.name);
  }
  ts += kTsTail;
  std::string head = "\nconst cams$count = " + std::to_string(n) + "\n" + slot_consts(true);
  head += "const cams$slots = [";
  for (size_t i = 0; i < slots().size(); i += 1) head += (i > 0 ? ", " : "") + json_string(slots()[i]);
  head += "]\nconst cams$names = [";
  for (size_t i = 0; i < n; i += 1) head += (i > 0 ? ", " : "") + json_string(plan.cams[i].name);
  head += "]\n";
  head += "const cams$kind = [" + int_row(plan, [](const CamPlan& c) { return c.kind_id; }) + "]\n";
  head += "const cams$flat = [" + int_row(plan, [](const CamPlan& c) { return int(c.flat); }) + "]\n";
  head += "const cams$yaw = [" + int_row(plan, [](const CamPlan& c) { return int(!c.yaw.empty()); }) + "]\n";
  head += "const cams$targeted = [" + int_row(plan, [](const CamPlan& c) { return int(!c.table.empty()); }) + "]\n";
  head += "const cams$blend_ticks = [" + int_row(plan, [](const CamPlan& c) { return c.blend; }) + "]\n";
  head += "const cams$eases = [" + int_row(plan, [](const CamPlan& c) { return ease_id(c.ease); }) + "]\n";
  head += "const cams$source = [\n" + param_rows(plan, true) + "]\n";
  head += "// Each camera's params, by slot: the source's, until an editor tunes one with cameras.set.\nexport const cams$params = cams$source.map((r) => r.slice())\n";
  head += "const cams$paths = [\n" + path_rows(plan, true) + "]\n";
  head += "const cams$reads = [" + int_row(plan, [](const CamPlan& c) { return int(c.read); }) + "]\n";
  head += "const cams$read_cols = ['eye_x', 'eye_y', 'eye_z', 'look_x', 'look_y', 'look_z', 'fov', 'size']\n";
  ts = head + ts + ts_tables_glue(plan);
  // What a host reads: each camera's frame and the view, the live one, and a param set live.
  ts += R"TS(
// The cameras, for a host: names, the rig's frames and view matrices, and a param tuned live (the editor's `cam set`).
export const cameras = {
  names: cams$names,
  slots: cams$slots,
  live(w) { return w.cams$.live },
  frame(w, i) { return i < 0 ? w.cams$.out : w.cams$.cams[i].f },
  view(f) { return cams$view(f) },
  tick(w, again = false) { cams$tick(w, again) },
  set(i, slot, value) { cams$params[i][slot] = value },
  // Every double the rig shows this tick, as hex bits: the live frame and each camera's, each with its view. C++'s
  // keel_cam_bits gives the same text.
  bits(w) {
    const word = new DataView(new ArrayBuffer(8))
    const hex = (x) => (word.setFloat64(0, x), word.getBigUint64(0).toString(16).padStart(16, '0'))
    const one = (f) => [...f.eye, ...f.look, ...f.up, f.fov, f.size, ...cams$view(f)].map(hex).join(' ')
    let out = 'live ' + w.cams$.live + ' from ' + w.cams$.from + ' ' + one(w.cams$.out)
    for (let i = 0; i < cams$count; i += 1) out += ' | ' + one(w.cams$.cams[i].f)
    return out
  },
}
)TS";
  code += ts;
  // world() holds the rig, step() runs it after the rules, settle() at tick 0 after begin (as new_game's settle).
  const auto replace = [&](const std::string& from, const std::string& to) {
    if (size_t at = code.find(from); at != std::string::npos) code.replace(at, from.size(), to);
  };
  replace("    tick: 0n,\n", std::string("    tick: 0n,\n    cams$: cams$rig(),\n") +
                                 (plan.reads() ? "    cams$read: { count: 0, name: [], eye_x: [], eye_y: [], eye_z: [], look_x: [], look_y: [], look_z: [], fov: [], size: [] },\n" : ""));
  if (plan.reads()) {
    for (const char* head : {"const tables: any = [\n", "const tables = [\n"}) {
      const size_t at = code.find(head);
      if (at == std::string::npos) continue;
      const size_t end = code.find("\n]\n", at);
      if (end != std::string::npos) {
        code.insert(end + 1, "  [\"camera\", \"molten\", \"cams$read\", [[\"name\", \"name\", M.list(M.text)], [\"eye_x\", \"eye_x\", M.list(M.real)], [\"eye_y\", \"eye_y\", M.list(M.real)], "
                             "[\"eye_z\", \"eye_z\", M.list(M.real)], [\"look_x\", \"look_x\", M.list(M.real)], [\"look_y\", \"look_y\", M.list(M.real)], [\"look_z\", \"look_z\", M.list(M.real)], "
                             "[\"fov\", \"fov\", M.list(M.real)], [\"size\", \"size\", M.list(M.real)], ]],\n");
      }
      break;
    }
  }
  replace("  w.tick += 1n\n}", "  w.tick += 1n\n  cams$tick(w)\n}");
  if (size_t at = code.find("\nfunction settle(w: any) {\n"); at != std::string::npos) {
    const size_t end = code.find("\n}\n", at + 1);
    if (end != std::string::npos) code.insert(end + 1, "  if (w.tick === 0n) cams$tick(w)\n");
  } else if (size_t at2 = code.find("\nfunction settle(w) {\n"); at2 != std::string::npos) {
    const size_t end = code.find("\n}\n", at2 + 1);
    if (end != std::string::npos) code.insert(end + 1, "  if (w.tick === 0n) cams$tick(w)\n");
  }
}

std::string camera_link_cpp(const CameraPlan& plan) {
  if (!plan.any()) return "";
  std::string statics;
  for (size_t i = 0; i < plan.cams.size(); i += 1) statics += (i > 0 ? ",\n    " : "") + json_string(camera_json(plan.cams[i]));
  std::string kinds;
  for (size_t i = 0; i < plan.cams.size(); i += 1) {
    std::string has;
    for (const auto& [p, v] : plan.cams[i].params) has += (has.empty() ? "" : " ") + std::string(p);
    kinds += (i > 0 ? ", " : "") + json_string(has);
  }
  std::string out = R"CPP(// molten_camera_link.hpp: the C calls the desktop host makes for the game's cameras (M16): `cams`, `cam use`, `cam set`,
// `cam blend` and the cameras in `objects`. Written by molten build --play. Do not edit.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace mol_cams {
// Each camera as the source has it (camera_json), and the params its kind has, by name.
inline const char* const kStatic[] = {
    )CPP" + statics + R"CPP(};
inline const char* const kHas[] = {)CPP" + kinds + R"CPP(};

inline std::string num(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.9g", v + 0.0);
  return b;
}
inline std::string three(const double* v) { return "[" + num(v[0]) + ", " + num(v[1]) + ", " + num(v[2]) + "]"; }
inline std::string frame_json(const molten_camera::Frame& f) {
  return "{\"eye\": " + three(f.eye) + ", \"look\": " + three(f.look) + ", \"up\": " + three(f.up) + ", \"fov\": " + num(f.fov) + ", \"size\": " + num(f.size) + "}";
}
inline int find(const char* id) {
  std::string s = id;
  if (s.rfind("camera:", 0) == 0) s = s.substr(7);
  for (int i = 0; i < molten_camera::kCount; i += 1) {
    if (s == molten_camera::kNames[i]) return i;
  }
  return -1;
}
inline bool has(int i, const std::string& field) {
  const std::string list = std::string(" ") + kHas[i] + " ";
  return list.find(" " + field + " ") != std::string::npos;
}
inline std::string names() {
  std::string out;
  for (int i = 0; i < molten_camera::kCount; i += 1) out += std::string(out.empty() ? "" : ", ") + molten_camera::kNames[i];
  return out;
}
inline molten_camera::Rig& rig() {
  static molten_camera::Rig none;
  return molten_game::the_game != nullptr ? molten_game::the_game->w.cams : none;
}
// One camera's static JSON with its params as they are now (tuned or not), and what's seen.
inline std::string camera(int i, bool with_frame) {
  std::string s = kStatic[i];
  const size_t from = s.find("\"params\": {"), to = s.find('}', from);
  std::string params;
  for (int k = 0; k < molten_camera::kSlots; k += 1) {
    if (!has(i, molten_camera::kSlotNames[k])) continue;
    params += std::string(params.empty() ? "" : ", ") + "\"" + molten_camera::kSlotNames[k] + "\": " + num(molten_camera::params[i][k]);
  }
  s.replace(from, to - from + 1, "\"params\": {" + params + "}");
  std::string tuned;
  for (int k = 0; k < molten_camera::kSlots; k += 1) {
    if (molten_camera::params[i][k] != molten_camera::kSource[i][k]) tuned += std::string(tuned.empty() ? "" : ", ") + "\"" + molten_camera::kSlotNames[k] + "\"";
  }
  s.insert(s.size() - 1, ", \"tuned\": [" + tuned + "], \"live\": " + (rig().live == i ? "true" : "false") + (with_frame ? ", \"frame\": " + frame_json(rig().cams[i].f) : ""));
  return s;
}
inline void out11(const molten_camera::Frame& f, double out[11]) {
  for (int k = 0; k < 3; k += 1) out[k] = f.eye[k], out[3 + k] = f.look[k], out[6 + k] = f.up[k];
  out[9] = f.fov, out[10] = f.size;
}
inline molten_camera::Frame in11(const double in[11]) {
  molten_camera::Frame f;
  for (int k = 0; k < 3; k += 1) f.eye[k] = in[k], f.look[k] = in[3 + k], f.up[k] = in[6 + k];
  f.fov = in[9], f.size = in[10];
  return f;
}
}  // namespace mol_cams

// How many cameras the game declares.
extern "C" int keel_cam_count() { return molten_camera::kCount; }
// `cams`: each camera, which is live, and a blend under way.
extern "C" const char* keel_cams() {
  static std::string out;
  molten_camera::Rig& rig = mol_cams::rig();
  std::string list;
  for (int i = 0; i < molten_camera::kCount; i += 1) list += std::string(list.empty() ? "" : ", ") + mol_cams::camera(i, true);
  const std::string blend = rig.from >= 0 ? "{\"from\": \"" + std::string(molten_camera::kNames[rig.from]) + "\", \"to\": \"" + molten_camera::kNames[rig.live] + "\", \"at\": " + std::to_string(rig.blend_at) +
                                                   ", \"ticks\": " + std::to_string(molten_camera::kBlend[rig.live]) + "}"
                                             : std::string("null");
  out = "{\"tick\": " + std::to_string(molten_game::the_game != nullptr ? molten_game::the_game->w.tick : 0) + ", \"live\": " +
        (rig.live >= 0 ? "\"" + std::string(molten_camera::kNames[rig.live]) + "\"" : std::string("null")) + ", \"blend\": " + blend + ", \"seen\": " + mol_cams::frame_json(rig.out) +
        ", \"count\": " + std::to_string(molten_camera::kCount) + ", \"cameras\": [" + list + "]}";
  return out.c_str();
}
// A camera's frame now (eye 3, look 3, up 3, fov, size): `live` (or "") is what the game shows, blends and all. 0 and why
// when there's no such camera.
extern "C" int keel_cam_frame(const char* id, double out[11], const char** said) {
  static std::string why;
  molten_camera::Rig& rig = mol_cams::rig();
  if (*id == 0 || std::strcmp(id, "live") == 0) {
    mol_cams::out11(rig.out, out);
    return 1;
  }
  const int i = mol_cams::find(id);
  if (i < 0) {
    why = std::string("no camera called ") + id + " is in this game: its cameras are " + mol_cams::names();
    *said = why.c_str();
    return 0;
  }
  mol_cams::out11(rig.cams[i].f, out);
  return 1;
}
// The view matrix of a frame, column by column, as the rig makes it.
extern "C" void keel_cam_view(const double frame[11], double m[16]) { molten_camera::view(mol_cams::in11(frame), m); }
// A blend between two frames at u (0 to 1) with an ease (linear, ease_in, ease_out, smooth), as a game's blend is.
extern "C" void keel_cam_mix(const double a[11], const double b[11], double u, const char* ease, double out[11]) {
  int e = 3;
  if (std::strcmp(ease, "linear") == 0) e = 0;
  if (std::strcmp(ease, "ease_in") == 0) e = 1;
  if (std::strcmp(ease, "ease_out") == 0) e = 2;
  molten_camera::Frame f;
  molten_camera::blend(mol_cams::in11(a), mol_cams::in11(b), molten_camera::ease(e, u < 0 ? 0 : (u > 1 ? 1 : u)), f);
  mol_cams::out11(f, out);
}
// `cam set ID FIELD VALUE`: a param, live, from this frame (the tick is worked out again). No value puts the source's back.
// A camera the game reads is refused: its frame is part of the replay, so a change to it is a `v` and a fresh start.
extern "C" int keel_cam_set(const char* id, const char* field, const char* value, const char** said) {
  static std::string line;
  const int i = mol_cams::find(id);
  const std::string f = field, v = value;
  const std::string head = std::string("Refused cam set ") + id + " " + f + (v.empty() ? "" : " " + v) + ": ";
  int slot = -1;
  for (int k = 0; k < molten_camera::kSlots; k += 1) {
    if (f == molten_camera::kSlotNames[k]) slot = k;
  }
  if (i < 0) line = head + "no camera called " + id + " is in this game: its cameras are " + mol_cams::names();
  else if (molten_camera::kRead[i] != 0) line = head + "the game reads camera " + molten_camera::kNames[i] + ", so its params are part of the replay: change the source and play from tick 0";
  else if (slot < 0 || !mol_cams::has(i, f)) line = head + "camera " + molten_camera::kNames[i] + " has no " + f + ": it has " + mol_cams::kHas[i];
  else {
    char* end = nullptr;
    const double x = v.empty() ? molten_camera::kSource[i][slot] : std::strtod(v.c_str(), &end);
    if (!v.empty() && (end == nullptr || *end != 0 || x != x || x - x != 0)) {
      line = head + "`" + v + "` isn't a number";
    } else {
      molten_camera::params[i][slot] = x;
      if (molten_game::the_game != nullptr) molten_camera::tick(molten_game::the_game->w, true);
      line = std::string("Tuned camera ") + molten_camera::kNames[i] + " " + f + (v.empty() ? " back to the source's " + mol_cams::num(x) : " to " + mol_cams::num(x)) + ": live, from this frame";
      *said = line.c_str();
      return 1;
    }
  }
  *said = line.c_str();
  return 0;
}
// The cameras as objects, for `objects`: comma-separated entries the host adds to its list.
extern "C" const char* keel_cam_objects() {
  static std::string out;
  out.clear();
  molten_camera::Rig& rig = mol_cams::rig();
  for (int i = 0; i < molten_camera::kCount; i += 1) {
    const molten_camera::Frame& f = rig.cams[i].f;
    std::string values;
    for (int k = 0; k < molten_camera::kSlots; k += 1) {
      if (!mol_cams::has(i, molten_camera::kSlotNames[k])) continue;
      const bool tuned = molten_camera::params[i][k] != molten_camera::kSource[i][k];
      values += std::string(values.empty() ? "" : ", ") + "\"" + molten_camera::kSlotNames[k] + "\": {\"value\": " + mol_cams::num(molten_camera::params[i][k]) + ", \"origin\": \"" + (tuned ? "tuned" : "source") + "\"}";
    }
    const std::string s = mol_cams::kStatic[i];
    const size_t t = s.find("\"target\": "), te = s.find(", \"when\"");
    out += std::string(out.empty() ? "" : ", ") + "{\"id\": \"camera:" + molten_camera::kNames[i] + "\", \"name\": \"" + molten_camera::kNames[i] + "\", \"kind\": \"camera\", \"what\": \"camera\", \"camera\": \"" +
           s.substr(s.find("\"kind\": ") + 9, s.find('"', s.find("\"kind\": ") + 9) - s.find("\"kind\": ") - 9) + "\", \"row\": " + std::to_string(i) + ", \"parent\": null, \"origin\": \"source\", \"pos\": " + mol_cams::three(f.eye) +
           ", \"look\": " + mol_cams::three(f.look) + ", \"target\": " + s.substr(t + 10, te - t - 10) + ", \"live\": " + (rig.live == i ? "true" : "false") + ", \"rot\": null, \"scale\": null, \"values\": {" + values + "}}";
  }
  return out.c_str();
}
// Every double the rig shows this tick, as hex bits, as the TS build's cameras.bits gives them.
extern "C" const char* keel_cam_bits() {
  static std::string out;
  molten_camera::Rig& rig = mol_cams::rig();
  const auto one = [](const molten_camera::Frame& f) {
    double m[16];
    molten_camera::view(f, m);
    const double all[11] = {f.eye[0], f.eye[1], f.eye[2], f.look[0], f.look[1], f.look[2], f.up[0], f.up[1], f.up[2], f.fov, f.size};
    std::string s;
    char b[20];
    const auto put = [&](double x) {
      uint64_t u;
      std::memcpy(&u, &x, 8);
      std::snprintf(b, sizeof b, "%016llx", (unsigned long long)u);
      s += std::string(s.empty() ? "" : " ") + b;
    };
    for (double x : all) put(x);
    for (double x : m) put(x);
    return s;
  };
  out = "live " + std::to_string(rig.live) + " from " + std::to_string(rig.from) + " " + one(rig.out);
  for (int i = 0; i < molten_camera::kCount; i += 1) out += " | " + one(rig.cams[i].f);
  return out.c_str();
}
)CPP";
  return out;
}

}  // namespace molten
