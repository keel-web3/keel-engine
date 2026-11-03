// `molten sections ENTRY`: every `target` section a game and its modules write, where each is, and its fix lines one
// field at a time, so a tool can show which section set a value and write a change back to its line.
#include <algorithm>
#include <cstdio>
#include <filesystem>

#include "format.hpp"
#include "json_read.hpp"
#include "project.hpp"
#include "target.hpp"
#include "target_groups.hpp"
#include "targets.hpp"
#include "tools.hpp"

namespace molten {

namespace {

namespace fs = std::filesystem;

void put_span(JsonValue& v, const Span& s) {
  v.set("line") = json_number(s.line);
  v.set("col") = json_number(s.col);
  v.set("endLine") = json_number(s.end_line);
  v.set("endCol") = json_number(s.end_col);
}

const char* piece_word(DK k) {
  switch (k) {
    case DK::Const: return "const";
    case DK::Fn: return "fn";
    case DK::Recipe: return "recipe";
    case DK::Event: return "event";
    case DK::Face: return "face";
    case DK::Kind: return "kind";
    case DK::Space: return "space";
    case DK::State: return "state";
    case DK::Screen: return "screen";
    case DK::Always: return "always";
    case DK::Anim: return "anim";
    case DK::Require: return "require";
    case DK::TypeStruct:
    case DK::TypeEnum: return "type";
    default: return "piece";
  }
}

// The last word of a fix's path says what it changes: art, anim, camera, rule or level.
std::string fix_kind(const std::string& path) {
  size_t dot = path.rfind('.');
  size_t bracket = path.rfind('[');
  if (bracket != std::string::npos && (dot == std::string::npos || bracket > dot)) return path.find(".level[") != std::string::npos ? "level" : "";
  std::string last = dot == std::string::npos ? path : path.substr(dot + 1);
  if (path.find(".anim.") != std::string::npos) return "anim";
  if (path.find(".rule.") != std::string::npos) return "rule";
  return last;
}

}  // namespace

int run_sections(const Args& a) {
  if (a.plain.size() != 1) return usage("sections takes an entry .mol", a.json);
  set_active_build("", "");
  Project project;
  Diagnostics diags;
  if (!load_project({a.plain[0]}, project, diags)) return report(visible(project, diags), a.json, "error", false);
  std::error_code ec;
  fs::path home = fs::weakly_canonical(fs::path(a.plain[0]).parent_path().empty() ? fs::path(".") : fs::path(a.plain[0]).parent_path(), ec);
  JsonValue out;
  out.set("schema") = json_text("molten-sections@1");
  out.set("entry") = json_text(a.plain[0]);
  JsonValue& list = out.set("sections");
  list.kind = JsonValue::Arr;
  for (const auto& m : project.modules) {
    const SourceFile& file = project.files[size_t(m->file)];
    fs::path at = fs::weakly_canonical(file.path, ec);
    // A module from another folder is shared with other games: a change there reaches them too.
    bool shared = at.parent_path() != home;
    // As a build reads it: in a file that names a class, a machine's name is that machine alone. In one that names none,
    // an old cut name, `target gbc` or `target n64`, stands for every class with that cut.
    bool fresh = false;
    for (const DeclP& d : m->decls) fresh = fresh || (d->kind == DK::Target && !class_of_section(d->name).empty());
    for (const DeclP& d : m->decls) {
      if (d->kind != DK::Target) continue;
      JsonValue s;
      s.set("name") = json_text(d->name);
      std::string cls = class_of_section(d->name);
      if (!cls.empty()) s.set("class") = json_text(cls);
      JsonValue& classes = s.set("classes");
      classes.kind = JsonValue::Arr;
      if (!cls.empty()) classes.items.push_back(json_text(cls));
      else if (!fresh) {
        for (const TargetClass& c : target_classes()) {
          if (c.cut == d->name) classes.items.push_back(json_text(c.id));
        }
      }
      // Its layer, weakest first: all, a group or filter, a class, a machine. And the targets it reaches.
      bool wide = d->name == "where" || is_group(d->name);
      if (classes.items.empty() && !wide) s.set("machine") = json_text(d->name);
      s.set("layer") = json_text(d->name == "all" ? "all" : wide ? "group" : !classes.items.empty() ? "class" : "machine");
      if (wide && d->name != "all") s.set("filter") = json_text(d->name == "where" ? d->filter : group_filter(d->name));
      JsonValue& reaches = s.set("reaches");
      reaches.kind = JsonValue::Arr;
      for (const TargetProfile& t : target_list().targets) {
        bool in = wide ? scope_reaches(d->name, d->filter, t) : classes.items.empty() ? t.id == d->name
                                                                                 : std::any_of(classes.items.begin(), classes.items.end(), [&](const JsonValue& c) { return c.text == t.cls; });
        if (in) reaches.items.push_back(json_text(t.id));
      }
      s.set("module") = json_text(m->name);
      s.set("file") = json_text(at.string());
      s.set("shared").kind = JsonValue::Bool;
      s.set("shared").yes = shared;
      put_span(s, d->span);
      JsonValue& fixes = s.set("fixes");
      fixes.kind = JsonValue::Arr;
      JsonValue& pieces = s.set("pieces");
      pieces.kind = JsonValue::Arr;
      for (const DeclP& p : d->members) {
        if (p->kind != DK::Fix) {
          JsonValue piece;
          piece.set("kind") = json_text(piece_word(p->kind));
          piece.set("name") = json_text(p->name);
          put_span(piece, p->span);
          pieces.items.push_back(piece);
          continue;
        }
        JsonValue f;
        std::string path = p->value ? format_expr(*p->value) : "";
        f.set("path") = json_text(path);
        f.set("kind") = json_text(fix_kind(path));
        if (p->target) f.set("value") = json_text(format_expr(*p->target));
        put_span(f, p->span);
        JsonValue& fields = f.set("fields");
        fields.kind = JsonValue::Arr;
        for (const FieldInit& field : p->fields) {
          JsonValue one;
          one.set("name") = json_text(field.name);
          one.set("value") = json_text(field.value ? format_expr(*field.value) : field.name);
          put_span(one, field.span);
          fields.items.push_back(one);
        }
        fixes.items.push_back(f);
      }
      list.items.push_back(s);
    }
  }
  if (a.json) {
    std::puts(write_json(out).c_str());
    return 0;
  }
  for (const JsonValue& s : list.items) {
    std::printf("target %s  %s:%d%s\n", s.str("name").c_str(), s.str("file").c_str(), int(s.find("line")->whole()), s.find("shared")->yes ? "  (shared module)" : "");
    for (const JsonValue& f : s.find("fixes")->items) std::printf("  fix %s\n", f.str("path").c_str());
    for (const JsonValue& p : s.find("pieces")->items) std::printf("  %s %s\n", p.str("kind").c_str(), p.str("name").c_str());
  }
  return 0;
}

}  // namespace molten
