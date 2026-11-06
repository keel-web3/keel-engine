#include "behaviours.hpp"

#include <filesystem>
#include <set>
#include <sstream>

#include "behaviour_runtime.hpp"
#include "format.hpp"
#include "from.hpp"
#include "json.hpp"
#include "tables.hpp"

namespace molten {
namespace {
LJ text(const std::string& s) { return mol_behaviour::str<LJ>(s); }
LJ object(std::vector<std::pair<std::string, LJ>> fields) { return mol_behaviour::object<LJ>(std::move(fields)); }
LJ number(long long n) { LJ j; j.kind = LJ::Num; j.text = std::to_string(n); return j; }
LJ boolean(bool yes) { LJ j; j.kind = LJ::Bool; j.yes = yes; return j; }
LJ array(std::vector<LJ> items) { LJ j; j.kind = LJ::Arr; j.items = std::move(items); return j; }
std::string qualified(const Project& p, const Decl& d) {
  for (const auto& m : p.modules) for (const auto& candidate : m->decls) if (candidate.get() == &d) return m->name + "." + d.name;
  return "";
}
LJ span(const Project& p, const Span& s) {
  return object({{"file", text(p.files[size_t(s.file)].path)}, {"line", number(s.line)}, {"column", number(s.col)}, {"endLine", number(s.end_line)}, {"endColumn", number(s.end_col)}});
}
bool u32(const Type* t) { return t && t->kind == TK::Int && t->bits == 32 && !t->is_signed && t->frac == 0 && !t->ranged; }
bool object_type(const Type* t) {
  if (!t || t->kind != TK::Struct || !t->decl || t->decl->members.size() != 2) return false;
  bool kind = false, key = false;
  for (const auto& m : t->decl->members) { kind = kind || (m->name == "kind" && m->vtype && m->vtype->kind == TK::Text); key = key || (m->name == "key" && u32(m->vtype)); }
  return kind && key;
}
LJ float_descriptor(const std::string& name, int bits) {
  const std::string high = bits == 32 ? "3.4028234663852886e38" : "1.7976931348623157e308";
  return object({{"kind", text("number")}, {"name", text(name)}, {"floatBits", number(bits)}, {"low", text("-" + high)}, {"high", text(high)}});
}
LJ descriptor(const Type* t) {
  if (!t) return object({{"kind", text("unsupported")}});
  std::string kind;
  switch (t->kind) {
    case TK::Bool: kind = "bool"; break;
    case TK::Text: kind = "text"; break;
    case TK::Vec3: return object({{"kind", text("vec3")}, {"name", text(t->name)}, {"element", float_descriptor("f64", 64)}});
    case TK::Float: return float_descriptor(t->name, t->rank == 1 ? 32 : 64);
    case TK::Int: {
      const Bounds b = bounds_of(t);
      return object({{"kind", text("number")}, {"name", text(t->name)}, {"low", text(number_text(b.lo, t->frac))}, {"high", text(number_text(b.hi, t->frac))}, {"frac", number(t->frac)}});
    }
    case TK::Enum: {
      std::vector<LJ> values;
      for (const auto& n : t->decl->names) values.push_back(text(n));
      return object({{"kind", text("enum")}, {"name", text(t->name)}, {"values", array(std::move(values))}});
    }
    case TK::Optional: return object({{"kind", text("optional")}, {"name", text(t->name)}, {"element", descriptor(t->elem)}});
    case TK::Struct: {
      if (object_type(t)) kind = "object";
      else if (t->decl && t->decl->members.size() == 4) {
        std::set<std::string> names;
        std::vector<LJ> fields;
        for (const auto& m : t->decl->members) {
          if (!m->vtype || m->vtype->kind != TK::Int || m->vtype->bits != 8 || m->vtype->is_signed) break;
          names.insert(m->name); fields.push_back(object({{"name", text(m->name)}, {"type", descriptor(m->vtype)}}));
        }
        if (names == std::set<std::string>{"r", "g", "b", "a"}) return object({{"kind", text("colour")}, {"name", text(t->name)}, {"fields", array(std::move(fields))}});
      }
      break;
    }
    default: break;
  }
  return object({{"kind", text(kind.empty() ? "unsupported" : kind)}, {"name", text(t->name)}});
}
bool supported(const Type* t) {
  if (t && t->kind == TK::Optional) return supported(t->elem);
  return mol_behaviour::get(descriptor(t), "kind").text != "unsupported";
}
void replace(std::string& text, const std::string& from, const std::string& to) {
  const size_t at = text.find(from);
  if (at != std::string::npos) text.replace(at, from.size(), to);
}
}  // namespace

bool has_behaviours(const Project& p) {
  for (const auto& m : p.modules) for (const auto& d : m->decls) if (d->behaviour) return true;
  return false;
}

void prepare_behaviours(Project& p, Diagnostics& diags) {
  std::map<std::string, int> kind_names;
  for (const auto& m : p.modules) for (const auto& d : m->decls) if (d->kind == DK::Kind) ++kind_names[d->name];
  for (const auto& m : p.modules) {
    int count = 0;
    for (const auto& d : m->decls) {
      if (!d->behaviour) continue;
      if (++count > 1) diags.add(Code::MOL1601, d->span, "a source file declares one behaviour");
      if (kind_names[d->name] != 1) diags.add(Code::MOL1601, d->span, "behaviour table names must be unique across all kinds in the loaded game");
      if (d->whole || d->has_params) diags.add(Code::MOL1601, d->span, "a behaviour has no parameters or whole cut; its rows come from attachments");
      bool prepared = false;
      for (const auto& f : d->members) prepared = prepared || (f->hidden && f->name == "owner_key");
      if (prepared) continue;
      for (const auto& f : d->members) {
        if (f->kind == DK::Key || f->kind == DK::In || f->name == "id" || f->name == "owner_key" || f->name == "owner_kind" || f->name.rfind("mol_override_", 0) == 0)
          diags.add(Code::MOL1601, f->span, "attachment identity inputs are supplied by the compiler: id, owner_kind, owner_key");
      }
      for (const auto& [name, type] : std::vector<std::pair<std::string, std::string>>{{"id", "u32"}, {"owner_kind", "text"}, {"owner_key", "u32"}}) {
        auto f = std::make_unique<Decl>(); f->kind = name == "id" ? DK::Key : DK::In; f->name = name; f->span = d->span; f->hidden = true;
        f->type = std::make_unique<TypeRef>(); f->type->name = type; f->type->span = d->span;
        d->members.push_back(std::move(f));
      }
    }
  }
}

void check_behaviours(Project& p, Diagnostics& diags) {
  for (const auto& m : p.modules) for (const auto& d : m->decls) {
    if (!d->behaviour) continue;
    for (const auto& f : d->members) {
      if (f->hidden || f->kind != DK::Var || (f->vtype && f->vtype->kind == TK::Error)) continue;
      if (!supported(f->vtype)) diags.add(Code::MOL1601, f->span, "behaviour field " + f->name + " has no supported attachment value type");
      const Type* t = f->vtype;
      if (t && ((t->kind == TK::Optional && object_type(t->elem)) || object_type(t))) {
        if (t->kind != TK::Optional || !f->value || f->value->kind != EK::None)
          diags.add(Code::MOL1601, f->span, "an object reference field is optional and starts at none; an attachment supplies a validated target");
      }
    }
  }
}

LJ behaviour_schema(const Project& p, bool locations) {
  std::vector<LJ> behaviours, kinds;
  for (const auto& m : p.modules) for (const auto& d : m->decls) {
    if (d->kind != DK::Kind) continue;
    if (!d->behaviour) {
      for (const auto& f : d->members) if (f->kind == DK::Key) kinds.push_back(object({{"name", text(d->name)}, {"key", text(f->name)}, {"u32", boolean(u32(f->vtype))}}));
      continue;
    }
    std::vector<LJ> fields;
    for (const auto& f : d->members) if (f->kind == DK::Var && !f->hidden) {
      const Decl* origin = f->origin_kind ? f->origin_kind : d.get();
      LJ fallback; bool known = f->value && table_default(*f->value, fallback);
      if (known && !mol_behaviour::fits(fallback, descriptor(f->vtype), std::vector<LJ>{}).empty()) known = false;
      if (known) fallback = mol_behaviour::logical(std::move(fallback), descriptor(f->vtype));
      if (!known) fallback = LJ{};
      const LJ field_type = f->vtype ? descriptor(f->vtype) : object({{"kind", text("unresolved")}, {"name", text(f->type ? format_type(*f->type) : "")}});
      fields.push_back(object({{"name", text(f->name)}, {"type", field_type}, {"writtenType", text(f->type ? format_type(*f->type) : "")}, {"default", fallback}, {"defaultKnown", boolean(known)}, {"defaultExpression", text(f->value ? format_expr(*f->value) : "")}, {"inherited", boolean(f->inherited != nullptr)}, {"origin", text(qualified(p, *origin))}, {"span", span(p, f->span)}}));
    }
    behaviours.push_back(object({{"name", text(m->name + "." + d->name)}, {"table", text(d->name)}, {"base", d->base_decl ? text(qualified(p, *d->base_decl)) : LJ{}}, {"baseName", d->base.empty() ? LJ{} : text(d->base)}, {"module", text(m->name)}, {"span", span(p, d->span)}, {"fields", array(std::move(fields))}}));
  }
  if (!locations) for (LJ& b : behaviours) {
    b.fields.erase(std::remove_if(b.fields.begin(), b.fields.end(), [](const auto& f) { return f.first == "span"; }), b.fields.end());
    for (auto& entry : b.fields) if (entry.first == "fields") for (LJ& field : entry.second.items)
      field.fields.erase(std::remove_if(field.fields.begin(), field.fields.end(), [](const auto& f) { return f.first == "span"; }), field.fields.end());
  }
  return object({{"schema", text("molten-behaviours@1")}, {"behaviours", array(std::move(behaviours))}, {"kinds", array(std::move(kinds))}});
}

std::vector<LevelProblem> validate_behaviours(const Project& p, const LJ& root, const std::vector<LJ>& owners) {
  std::vector<std::pair<std::string, LJ>> spawns;
  std::string code;
  size_t index = 0;
  const std::string why = mol_behaviour::append(root, behaviour_schema(p), owners, spawns, &code, &index);
  if (why.empty()) return {};
  const LJ& rows = mol_behaviour::get(root, "behaviours");
  const int line = index < rows.items.size() ? rows.items[index].line : rows.line;
  return {{code == "MOL1602" ? Code::MOL1602 : Code::MOL1603, line, why}};
}

void behaviour_source_diagnostics(Project& p, Diagnostics& diags) {
  if (diags.empty()) return;
  const auto source_errors = diags.all();
  for (const auto& m : p.modules) for (const auto& d : m->decls) {
    if (d->kind != DK::LevelFile) continue;
    const auto path = std::filesystem::path(p.files[size_t(m->file)].path).parent_path() / d->label.substr(1, d->label.size() - 2);
    std::string source, why; LJ root;
    if (!read_source(path.string(), source) || !parse_lj(source, root, why)) continue;
    for (const auto& a : mol_behaviour::get(root, "behaviours").items) {
      const std::string name = mol_behaviour::get(a, "behaviour").text;
      const size_t dot = name.rfind('.');
      std::set<std::string> reachable;
      if (dot != std::string::npos) reachable.insert(name.substr(0, dot));
      bool grew = true;
      while (grew) {
        grew = false;
        for (const auto& home : p.modules) if (reachable.count(home->name))
          for (const auto& use : home->decls) if (use->kind == DK::Use) grew = reachable.insert(use->name).second || grew;
      }
      for (const auto& error : source_errors) {
        if (error.code == Code::MOL1602 || error.code == Code::MOL1603 || error.span.file < 0 || size_t(error.span.file) >= p.files.size()) continue;
        const auto& source_file = p.files[size_t(error.span.file)];
        const std::string& file = source_file.path;
        bool matches = false;
        for (const auto& home : p.modules) if (home->file == error.span.file && reachable.count(home->name)) matches = true;
        // A parser error has no Module. Read only its first declaration, never reinterpret its expressions.
        if (!matches) {
          std::istringstream lines(source_file.text);
          for (std::string line; std::getline(lines, line);) {
            const size_t first = line.find_first_not_of(" \t\r");
            if (first == std::string::npos || line.compare(first, 2, "//") == 0) continue;
            std::istringstream words(line); std::string word, module; words >> word >> module;
            matches = word == "module" && reachable.count(module);
            break;
          }
        }
        if (matches) diags.add(Code::MOL1602, error.span, mol_behaviour::context(a) + ": " + path.string() + ":" + std::to_string(a.line) + ": source fails " + catalog_entry(error.code).name + " at " + file + ":" + std::to_string(error.span.line));
      }
    }
  }
}

std::string behaviour_level_cpp(std::string code, const std::string& schema) {
  if (schema.empty()) return code;
  const std::string helper = "inline bool do_attach(World& w, const std::string& name, const mol::Json& j);\n" + std::string(kBehaviourRuntimeCpp) + "\ninline const mol::Json& behaviour_schema() {\n  static const mol::Json schema = [] { const std::string text = " + json_string(schema) + "; mol::JsonReader r(text); return r.value(); }();\n  return schema;\n}\n";
  replace(code, "// Spawns each placed thing, in the level's order.", helper + "\n// Spawns each placed thing, in the level's order.");
  // spawns contains the actually solved/generated/locked rows, using each kind's ordinary key field.
  const std::string append = R"CPP(  std::vector<mol::Json> behaviour_owners;
  for (const auto& row : spawns) {
    const auto* kind = mol_behaviour::named(mol_behaviour::get(behaviour_schema(), "kinds"), row.first);
    if (kind) behaviour_owners.push_back(mol_behaviour::object<mol::Json>({{"kind", mol_behaviour::str<mol::Json>(row.first)}, {"key", mol_behaviour::get(row.second, mol_behaviour::get(*kind, "key").text)}}));
  }
  std::string behaviour_code;
  if (std::string why = mol_behaviour::append(level, behaviour_schema(), behaviour_owners, spawns, &behaviour_code); !why.empty()) return behaviour_code + ": " + why;
)CPP";
  replace(code, "  std::vector<std::pair<std::string, mol::Json>> spawns;\n", "  if (std::string why = mol_behaviour::outside(level, behaviour_schema()); !why.empty()) return \"MOL1603: \" + why;\n  std::vector<std::pair<std::string, mol::Json>> spawns;\n");
  replace(code, "  if (w != nullptr) {\n", append + "  if (w != nullptr) {\n");
  replace(code, "do_spawn(*w, kind, v);", "if (!do_spawn(*w, kind, v)) do_attach(*w, kind, v);");
  return code;
}
}  // namespace molten
