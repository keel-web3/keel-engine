// Applying a target: its cuts replace pieces, its fixes change what they name, and every other target's block goes.
// This runs on the syntax tree before checking, so a cut is checked as what it becomes, and every lowering sees one game.
#include "target.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "format.hpp"
#include "parser.hpp"
#include "target_groups.hpp"
#include "targets.hpp"
#include "weights.hpp"

namespace molten {

namespace {

std::string& active() {
  static std::string name;
  return name;
}

// A console inside a class: the class's cut applies, then this block's fixes on top.
std::string& overlay() {
  static std::string name;
  return name;
}

// The class of a machine's build, set with the build. It counts only while the active target is that class's cut.
std::string& build_class() {
  static std::string id;
  return id;
}

// The machine a build is for, so a group or filter can read its facts. Set with the build, like the class.
std::string& build_machine() {
  static std::string id;
  return id;
}

// The support grid's look at what a machine makes of the shared game alone: no section applies.
bool& bare() {
  static bool on = false;
  return on;
}

// A file that names a class in a `target` line reads every machine name as that machine alone. A file that names none
// reads an old cut name, `target gbc` or `target n64`, as the whole class, as it always has.
bool names_a_class(const Module& m) {
  for (const DeclP& d : m.decls) {
    if (d->kind == DK::Target && !class_of_section(d->name).empty()) return true;
  }
  return false;
}

Decl* find_base(Project& project, const Decl& piece) {
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->kind == piece.kind && d->name == piece.name) return d.get();
    }
  }
  return nullptr;
}

bool same_slot(const Decl& a, const Decl& b) {
  if (a.kind == DK::Var || a.kind == DK::Let || a.kind == DK::Art || a.kind == DK::In) {
    if (b.kind != DK::Var && b.kind != DK::Let && b.kind != DK::Art && b.kind != DK::In) return false;
    return a.name == b.name;
  }
  return a.kind == b.kind && !a.name.empty() && a.name == b.name;
}

// Where a section's piece came from, for what it records.
struct From {
  std::string section, layer;
};

// A stand-in keeps the shape of what it stands in for, so no other code sees a difference.
// A number's storage: a machine's section may hold a real as fixed point or an int narrower, which is how a game fits a
// small machine until `type` lines (M9) say it once for the whole type. The field keeps its shape.
bool number_storage(const std::string& t) {
  static const char* words[] = {"i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "f32", "f64", "q4", "q8", "q12", "num", "int", "real"};
  for (const char* w : words) {
    if (t == w || t.rfind(std::string(w) + " ", 0) == 0) return true;
  }
  return false;
}

void same_shape(const Decl& base, const Decl& part, const std::string& path, Diagnostics& diags) {
  std::string had = shape_of(base), has = shape_of(part);
  if (had.empty() || has.empty() || had == has) return;
  bool field = base.kind == DK::Var || base.kind == DK::Key || base.kind == DK::In || base.kind == DK::FaceField;
  if (field && part.kind == base.kind && number_storage(had) && number_storage(has)) return;
  diags.add(Code::MOL0527, part.span, "this part stands in for `" + path + "`, which is " + had + ", and it is " + has + ": give it the same shape");
}

std::string member_path(const Decl& owner, const Decl& m) {
  if (m.name.empty() || m.kind == DK::Draw || m.kind == DK::Show) return owner.name + ": " + piece_header(m);
  return owner.name + "." + m.name;
}

void merge_cut(Project& project, Decl& base, Decl& cut, const From& from, Diagnostics& diags) {
  for (DeclP& m : cut.members) {
    bool replaced = false;
    if (!m->cut_none && m->kind != DK::Tier) project.parts.push_back({member_path(base, *m), from.section, from.layer, m->span, false});
    for (size_t i = 0; i < base.members.size(); i += 1) {
      if (!same_slot(*base.members[i], *m)) continue;
      if (!m->cut_none) same_shape(*base.members[i], *m, member_path(base, *m), diags);
      if (m->cut_none) base.members.erase(base.members.begin() + long(i));
      else base.members[i] = std::move(m);
      replaced = true;
      break;
    }
    if (!replaced && !m->cut_none) base.members.push_back(std::move(m));
    if (!replaced && m != nullptr && m->cut_none) {
      // `table none` names no table: it takes every table of that shape.
      DK shape = m->kind;
      base.members.erase(std::remove_if(base.members.begin(), base.members.end(), [&](const DeclP& x) { return x->kind == shape; }), base.members.end());
    }
  }
}

const Expr* path_root(const Expr& e) {
  const Expr* at = &e;
  while (at->kind == EK::Field || at->kind == EK::Index || at->kind == EK::Paren) at = at->kids[0].get();
  return at;
}

// Dots of a path, outermost last: `ship(...).art` is [ship, art].
std::vector<std::string> path_words(const Expr& e) {
  std::vector<std::string> out;
  const Expr* at = &e;
  while (true) {
    if (at->kind == EK::Field) {
      out.insert(out.begin(), at->text);
      at = at->kids[0].get();
    } else if (at->kind == EK::Index) {
      out.insert(out.begin(), "[" + format_expr(*at->kids[1]) + "]");
      at = at->kids[0].get();
    } else if (at->kind == EK::Call) {
      at = at->kids[0].get();
    } else {
      out.insert(out.begin(), at->text);
      return out;
    }
  }
}

Decl* find_decl(Project& project, DK kind, const std::string& name) {
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->kind == kind && d->name == name) return d.get();
    }
  }
  return nullptr;
}

ExprP take_value(Decl& fix) { return std::move(fix.target); }

void fix_rule(Project&, Decl& kind, const std::string& rule_name, Decl& fix, Diagnostics& d) {
  for (DeclP& m : kind.members) {
    if (m->kind != DK::Rule || m->name != rule_name) continue;
    Stmt* assign = nullptr;
    int writes = 0;
    for (StmtP& s : m->body.stmts) {
      if (s->kind == SK::Assign) {
        assign = s.get();
        writes += 1;
      }
    }
    if (writes != 1 || !fix.target) {
      d.add(Code::MOL0514, fix.span, "`fix " + kind.name + ".rule." + rule_name + " = ...` gives one value, and this rule doesn't write exactly one");
      return;
    }
    assign->b = take_value(fix);
    Block body;
    for (StmtP& s : m->body.stmts) {
      if (s.get() == assign) body.stmts.push_back(std::move(s));
    }
    m->body = std::move(body);
    return;
  }
  d.add(Code::MOL0514, fix.span, kind.name + " has no rule `" + rule_name + "`");
}

void fix_art(Project& project, Decl& fix, const std::vector<std::string>& words, Diagnostics& d) {
  const Expr* root = &*fix.value;
  while (root->kind == EK::Field || root->kind == EK::Index) root = root->kids[0].get();
  Decl* recipe = find_decl(project, DK::Recipe, words[0]);
  if (recipe == nullptr) {
    d.add(Code::MOL0514, fix.span, "no recipe is named `" + words[0] + "`");
    return;
  }
  if (words.size() >= 4 && words[words.size() - 2] == "level") {
    const std::string name = words.back().substr(1, words.back().size() - 2);
    if (!fix.target) {
      d.add(Code::MOL0514, fix.span, "a level takes a value: `fix ...level[low] = my.low(identity)`");
      return;
    }
    for (DeclP& m : recipe->members) {
      if (m->kind == DK::Level && m->name == name) {
        m->value = take_value(fix);
        return;
      }
    }
    DeclP level = std::make_unique<Decl>();
    level->kind = DK::Level;
    level->span = fix.span;
    level->name = name;
    level->value = take_value(fix);
    recipe->members.push_back(std::move(level));
    return;
  }
  SpriteFix sprite;
  sprite.span = fix.span;
  sprite.recipe = words[0];
  bool has_view = false;
  for (const FieldInit& f : fix.fields) {
    std::string value = format_expr(*f.value);
    if (f.name == "view") {
      has_view = true;
      sprite.view = value;
    } else if (f.name == "size") {
      sprite.size = std::atoi(value.c_str());
    } else if (f.name == "colours") {
      sprite.colours = std::atoi(value.c_str());
    } else if (f.name == "style") {
      sprite.style = value;
    } else if (f.name == "as") {
      sprite.name = value;
    } else if (f.name == "mesh") {
      sprite.mesh = std::atoi(value.c_str());
    } else if (f.name == "far") {
      sprite.far = std::atoi(value.c_str());
    } else {
      d.add(Code::MOL0514, f.span, "a sprite fix takes view, size, colours, style, as, mesh and far");
    }
  }
  static const char* const views[] = {"one", "four", "eight", "sixteen", "top", "side"};
  if (!has_view || std::none_of(views, views + 6, [&](const char* v) { return sprite.view == v; })) {
    d.add(Code::MOL0515, fix.span, "`" + sprite.view + "` isn't a view");
    return;
  }
  static const char* const three_d[] = {"n64", "ps1", "saturn", "ds", "psp", "ps2", "gamecube", "wii", "3ds", "new3ds", "dreamcast", "xbox", "ps3", "xbox360", "wiiu"};
  bool early_3d = std::any_of(three_d, three_d + 15, [&](const char* t) { return project.target == t; });
  if (early_3d ? (sprite.size != 16 && sprite.size != 32) || sprite.colours != 15 || sprite.far > sprite.mesh : sprite.size != 16 || sprite.colours != 3 || sprite.mesh != 0) {
    d.add(Code::MOL0515, fix.span, early_3d ? "a sheet here is 16 or 32 pixels and 15 colours, and `far` is no more than `mesh`" : "a sheet is 16 pixels and 3 colours so far, the shape a two-sprite ship takes");
    return;
  }
  if (root->kind != EK::Call) {
    d.add(Code::MOL0515, fix.span, "a sheet is made at build time, so name its key: `" + words[0] + "(seed: 7, ...)`");
    return;
  }
  for (size_t i = 1; i < root->kids.size(); i += 1) {
    std::string name = i - 1 < root->arg_names.size() ? root->arg_names[i - 1] : "";
    sprite.args.emplace_back(name, format_expr(*root->kids[i]));
  }
  if (sprite.name.empty()) sprite.name = "sheet" + std::to_string(project.sprites.size());
  // A console's own fix takes the place of the class's fix for the same key.
  for (SpriteFix& known : project.sprites) {
    if (known.recipe == sprite.recipe && known.args == sprite.args) {
      known = sprite;
      return;
    }
  }
  project.sprites.push_back(sprite);
}

ExprP int_expr(const Span& span, long long value) {
  ExprP e = std::make_unique<Expr>();
  e->kind = EK::Int;
  e->span = span;
  e->text = std::to_string(std::llabs(value));
  if (value >= 0) return e;
  ExprP minus = std::make_unique<Expr>();
  minus->kind = EK::Unary;
  minus->span = span;
  minus->text = "-";
  minus->kids.push_back(std::move(e));
  return minus;
}

// A view as a number a rule can read: how many angles, or -1 top, -2 side. 0 isn't a view.
int view_number(const std::string& word) {
  if (word == "one") return 1;
  if (word == "four") return 4;
  if (word == "eight") return 8;
  if (word == "sixteen") return 16;
  if (word == "top") return -1;
  return word == "side" ? -2 : 0;
}

Decl* find_const(Project& project, const std::string& name) { return find_decl(project, DK::Const, name); }

void fix_view(Decl& target, const FieldInit& f, Diagnostics& d) {
  std::string word = format_expr(*f.value);
  int view = view_number(word);
  if (view == 0) d.add(Code::MOL0515, f.span, "`" + word + "` isn't a view");
  else target.value = int_expr(f.span, view);
}

void fix_anim(Project& project, Decl& fix, const std::vector<std::string>& words, Diagnostics& d) {
  auto at = std::find(words.begin(), words.end(), "anim");
  if (at + 1 == words.end()) {
    d.add(Code::MOL0514, fix.span, "`.anim` needs a name after it");
    return;
  }
  Decl* anim = find_decl(project, DK::Anim, *(at + 1));
  if (anim == nullptr || anim->label != words[0]) {
    d.add(Code::MOL0514, fix.span, "no `anim " + *(at + 1) + " on " + words[0] + "` is declared");
    return;
  }
  if (fix.fields.empty()) d.add(Code::MOL0514, fix.span, "an animation fix takes frames and view");
  for (FieldInit& f : fix.fields) {
    if (f.name == "frames") {
      long long frames = std::strtoll(format_expr(*f.value).c_str(), nullptr, 10);
      if (frames < 1) d.add(Code::MOL0515, f.span, "an animation has at least one frame");
      else find_const(project, anim->name + "_frames")->value = int_expr(f.span, frames);
    } else if (f.name == "view") {
      fix_view(*find_const(project, anim->name + "_views"), f, d);
    } else {
      d.add(Code::MOL0514, f.span, "an animation fix takes frames and view");
    }
  }
}

// The game's camera is `const CAMERA` and `const CAMERA_VIEW`, so `= top_down` is checked like any value.
void fix_camera(Project& project, Decl& fix, const std::vector<std::string>& words, Diagnostics& d) {
  if (words[0] != "game") {
    d.add(Code::MOL0514, fix.span, "a camera fix reads `fix game.camera = ...` or `fix game.camera view: top`");
    return;
  }
  Decl* camera = find_const(project, "CAMERA");
  if (camera == nullptr) {
    d.add(Code::MOL0514, fix.span, "this game declares no `const CAMERA`");
    return;
  }
  if (fix.target) camera->value = take_value(fix);
  for (FieldInit& f : fix.fields) {
    Decl* view = f.name == "view" ? find_const(project, "CAMERA_VIEW") : nullptr;
    if (view == nullptr) d.add(Code::MOL0514, f.span, f.name == "view" ? "this game declares no `const CAMERA_VIEW`" : "a camera fix takes a value and view");
    else fix_view(*view, f, d);
  }
}

// `fix PATH generate: MODE`: when a path generates on this target. A class with a shared cut builds everything ahead.
void fix_generate(Project& project, Decl& fix, const std::string& section, Diagnostics& d) {
  if (fix.fields.size() != 1 || fix.target) {
    d.add(Code::MOL0514, fix.span, "a generate fix reads `fix PATH generate: build`, and nothing else on its line");
    return;
  }
  std::string mode = format_expr(*fix.fields[0].value);
  static const char* const modes[] = {"build", "first_run", "on_load", "live"};
  if (std::none_of(modes, modes + 4, [&](const char* m) { return mode == m; })) {
    d.add(Code::MOL0515, fix.fields[0].span, "`" + mode + "` isn't a generation mode: build, first_run, on_load or live");
    return;
  }
  // A shared cut is a cartridge's build: its active target is the cut's name.
  const bool ahead = std::any_of(target_classes().begin(), target_classes().end(), [&](const TargetClass& c) { return !c.cut.empty() && c.cut == project.target; });
  if (ahead && mode != "build") {
    d.add(Code::MOL0515, fix.fields[0].span, "`" + mode + "` doesn't reach " + (build_machine().empty() ? project.target : build_machine()) +
                                                 ": its class builds every path ahead, since a cartridge can't run a recipe, so only `generate: build` does");
    return;
  }
  std::vector<std::string> words = path_words(*fix.value);
  if (find_decl(project, DK::Recipe, words[0]) == nullptr) {
    d.add(Code::MOL0514, fix.span, "no recipe is named `" + words[0] + "`: a generate fix names a recipe's path");
    return;
  }
  std::string path = format_expr(*fix.value);
  for (GenerateLine& g : project.generate) {
    if (g.path == path) {
      g = {path, mode, section};
      return;
    }
  }
  project.generate.push_back({path, mode, section});
}

bool is_generate(const Decl& fix) {
  return std::any_of(fix.fields.begin(), fix.fields.end(), [](const FieldInit& f) { return f.name == "generate"; });
}

void apply_fix(Project& project, Decl& fix, Diagnostics& d) {
  std::vector<std::string> words = path_words(*fix.value);
  if (std::find(words.begin(), words.end(), "anim") != words.end()) {
    fix_anim(project, fix, words, d);
    return;
  }
  if (std::find(words.begin(), words.end(), "camera") != words.end()) {
    fix_camera(project, fix, words, d);
    return;
  }
  if (std::find(words.begin(), words.end(), "texture") != words.end()) {
    d.add(Code::MOL0601, fix.span, "`fix` on textures isn't lowered yet");
    return;
  }
  auto rule_at = std::find(words.begin(), words.end(), "rule");
  if (rule_at != words.end() && rule_at + 1 != words.end()) {
    Decl* kind = find_decl(project, DK::Kind, words[0]);
    if (kind == nullptr) {
      d.add(Code::MOL0514, fix.span, "no kind is named `" + words[0] + "`");
      return;
    }
    fix_rule(project, *kind, *(rule_at + 1), fix, d);
    return;
  }
  if (std::find(words.begin(), words.end(), "art") != words.end()) {
    fix_art(project, fix, words, d);
    return;
  }
  d.add(Code::MOL0514, fix.span, "`" + format_expr(*fix.value) + "` isn't a path a fix can change");
}

// What a piece of a section sets, as paths: a fix's path, a module-level piece's name, or each member of a cut.
std::vector<std::pair<std::string, Span>> paths_of(const Decl& piece) {
  std::vector<std::pair<std::string, Span>> out;
  if (piece.kind == DK::Require) return out;
  if (piece.kind == DK::Fix) {
    out.emplace_back(format_expr(*piece.value) + (is_generate(piece) ? " generate" : ""), piece.span);
  } else if ((piece.kind == DK::Kind || piece.kind == DK::State || piece.kind == DK::Screen) && !piece.whole) {
    for (const DeclP& m : piece.members) out.emplace_back(piece.name + "." + m->name, m->span);
  } else {
    out.emplace_back(piece.name, piece.span);
  }
  return out;
}

std::string section_label(const Decl& d) { return d.name == "where" ? "where " + d.filter : d.name; }

void group_conflicts(const std::vector<std::pair<Module*, DeclP>>& all, const std::vector<std::pair<Module*, DeclP>>& groups, Diagnostics& diags) {
  for (const auto* layer : {&all, &groups}) {
    // Only blocks of one layer meet: a group is stronger than all, and wins over it like any stronger layer.
    std::map<std::string, const Decl*> seen;
    for (const auto& [module, block] : *layer) {
      for (const DeclP& piece : block->members) {
        for (const auto& [path, span] : paths_of(*piece)) {
          auto [it, added] = seen.emplace(path, block.get());
          if (added || it->second == block.get()) continue;
          const Decl& first = *it->second;
          std::string both;
          int count = 0;
          for (const TargetProfile& t : target_list().targets) {
            if (!scope_reaches(first.name, first.filter, t) || !scope_reaches(block->name, block->filter, t)) continue;
            count += 1;
            if (count <= 6) both += std::string(both.empty() ? "" : ", ") + t.id;
          }
          if (count > 6) both += " and " + std::to_string(count - 6) + " more";
          std::string a = section_label(first), b = section_label(*block);
          std::string names = a == b ? "two `target " + a + "` blocks" : "`target " + a + "` and `target " + b + "`";
          diags.add(Code::MOL0519, span, names + " both set `" + path + "`, and both reach " + both + ": keep it in one, or move it to a machine section such as `target " + both.substr(0, both.find(',')) + "`");
        }
      }
    }
  }
}

// Whether the game, as this build has it, declares a name: `fog`, or a member as `Ship.shield`.
bool declares(const Project& project, const std::string& name) {
  size_t dot = name.find('.');
  std::string head = name.substr(0, dot);
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->name != head || d->kind == DK::Use || d->kind == DK::Module || d->kind == DK::Target) continue;
      if (dot == std::string::npos) return true;
      for (const DeclP& member : d->members) {
        if (member->name == name.substr(dot + 1)) return true;
      }
    }
  }
  return false;
}

}  // namespace

void expand_anims(Module& module, Diagnostics& diags) {
  std::vector<DeclP> made;
  for (DeclP& a : module.decls) {
    if (a->kind != DK::Anim) continue;
    long long frames = 1;
    int views = 1;
    for (const FieldInit& f : a->fields) {
      std::string word = f.value ? format_expr(*f.value) : "";
      if (f.name == "frames") frames = std::strtoll(word.c_str(), nullptr, 10);
      else if (f.name == "view") views = view_number(word);
      else diags.add(Code::MOL0514, f.span, "an animation takes frames and view");
    }
    if (frames < 1 || views == 0) diags.add(Code::MOL0515, a->span, "an animation has at least one frame, and a view from one, four, eight, sixteen, top, side");
    auto constant = [&](const std::string& name, long long value) {
      DeclP c = std::make_unique<Decl>();
      c->kind = DK::Const;
      c->span = a->span;
      c->name = name;
      c->type = std::make_unique<TypeRef>();
      c->type->span = a->span;
      c->type->name = "i32";
      c->value = int_expr(a->span, value);
      made.push_back(std::move(c));
    };
    constant(a->name + "_frames", frames);
    constant(a->name + "_views", views);
  }
  for (DeclP& c : made) module.decls.push_back(std::move(c));
}

void set_active_target(const std::string& name) { active() = name; }
void set_bare_build(bool on) { bare() = on; }
void set_active_fix(const std::string& name) { overlay() = name; }

void set_active_build(const std::string& cls, const std::string& machine) {
  const TargetClass* c = find_class(cls);
  build_class() = c != nullptr && !c->cut.empty() ? cls : "";
  build_machine() = machine;
  active() = build_class().empty() ? machine : c->cut;
  overlay() = build_class().empty() ? "" : machine;
}

void set_active_section(const std::string& name) {
  const TargetProfile* t = name.empty() ? nullptr : target_list().find(name);
  if (t != nullptr) {
    set_active_build(t->cls, t->id);
    return;
  }
  set_active_build("", "");
  set_active_target(name);
}

std::string class_section(const std::string& cls) {
  const TargetClass* c = find_class(cls);
  if (c == nullptr || c->cut.empty()) return "";
  std::string out;
  for (char ch : cls) {
    if (ch != '-') out += ch;
  }
  return out;
}

std::string class_of_section(const std::string& name) {
  for (const TargetClass& c : target_classes()) {
    if (!name.empty() && class_section(c.id) == name) return c.id;
  }
  return "";
}

int rename_sections(const std::string& text, Module& module) {
  if (names_a_class(module)) return 0;
  int renamed = 0;
  for (size_t i = module.decls.size(); i-- > 0;) {
    Decl& d = *module.decls[i];
    if (d.kind != DK::Target) continue;
    std::vector<std::string> classes;
    for (const TargetClass& c : target_classes()) {
      if (c.cut == d.name) classes.push_back(c.id);
    }
    if (classes.empty()) continue;
    d.name = class_section(classes[0]);
    renamed += 1;
    // Each other class gets its own copy of the same block, read again from the text.
    for (size_t k = classes.size(); k-- > 1;) {
      Diagnostics ignored;
      std::unique_ptr<Module> again = parse_module(text, module.file, ignored);
      DeclP copy = std::move(again->decls[i]);
      copy->name = class_section(classes[k]);
      copy->leading.clear();
      copy->blank_before = true;
      module.decls.insert(module.decls.begin() + long(i) + 1, std::move(copy));
    }
  }
  return renamed;
}

const std::string& active_fix() { return overlay(); }
const std::string& active_target() { return active(); }
const std::string& active_machine() { return build_machine(); }

KeepActive::KeepActive() : target_(active()), cls_(build_class()), machine_(build_machine()), fix_(overlay()), bare_(bare()) {}
KeepActive::~KeepActive() { active() = target_, build_class() = cls_, build_machine() = machine_, overlay() = fix_, bare() = bare_; }

void apply_target(Project& project, const std::string& target, Diagnostics& diags) {
  project.target = target;
  // Stubs reach back into the game for its types, so going through them doesn't make a module part of this build.
  std::set<Module*> ours;
  std::vector<Module*> walk;
  for (auto& m : project.modules) {
    if (project.files[size_t(m->file)].requested) walk.push_back(m.get());
  }
  while (!walk.empty()) {
    Module* at = walk.back();
    walk.pop_back();
    if (!ours.insert(at).second) continue;
    for (DeclP& d : at->decls) {
      if (d->kind != DK::Use) continue;
      for (auto& m : project.modules) {
        if (m->name == d->name && m->name != "stubs") walk.push_back(m.get());
      }
    }
  }
  // Which class this is a build of: a machine's build, or a class's section named on its own (`check` plays each).
  std::string cls = !build_class().empty() && find_class(build_class())->cut == target ? build_class() : class_of_section(target);
  std::string machine = cls == build_class() ? overlay() : "";
  if (!cls.empty()) project.target = find_class(cls)->cut, project.lowers_cut = true;
  // The machine whose facts the groups read: only a machine's own build, never a section played alone.
  const TargetProfile* prof = nullptr;
  if (!build_machine().empty() && (target == build_machine() || (!cls.empty() && cls == build_class()))) prof = target_list().find(build_machine());
  std::set<const Module*> new_names;
  for (auto& m : project.modules) {
    if (names_a_class(*m)) new_names.insert(m.get());
  }
  // A class's section played alone, as a class's replay is: the groups that reach every machine of it are the class's
  // too. A group that reaches only some is played through each of those machines instead.
  std::vector<const TargetProfile*> of_class;
  if (prof == nullptr && !cls.empty() && machine.empty()) {
    for (const TargetProfile& t : target_list().targets) {
      if (t.cls == cls) of_class.push_back(&t);
    }
  }
  auto reaches = [&](const Decl& d) {
    if (prof != nullptr) return scope_reaches(d.name, d.filter, *prof);
    return !of_class.empty() && std::all_of(of_class.begin(), of_class.end(), [&](const TargetProfile* t) { return scope_reaches(d.name, d.filter, *t); });
  };
  // The layer a block is in, weakest first: 0 all, 1 a group or filter, 2 the class's, 3 the machine's, -1 not here.
  auto layer = [&](const Module& m, const Decl& d) {
    if (bare()) return -1;
    if (is_group(d.name) || d.name == "where") {
      if (!reaches(d)) return -1;
      return d.name == "all" ? 0 : 1;
    }
    if (cls.empty()) {
      if (prof != nullptr) return d.name == target ? 3 : -1;
      return d.name == target || d.name == overlay() ? 2 : -1;
    }
    const std::string& cut = find_class(cls)->cut;
    bool fresh = new_names.count(&m) != 0;
    if (d.name == (fresh ? class_section(cls) : cut)) return 2;
    if (!machine.empty() && d.name == machine && (fresh || machine != cut)) return 3;
    return -1;
  };
  // Blocks come off first, so a cut can find what it cuts in any module. Weaker layers go first, so where two set one
  // thing, the stronger wins: the machine's over the class's over a group's over all's.
  std::vector<std::pair<std::string, DeclP>> fixes;
  struct Piece {
    Module* module;
    DeclP piece;
    From from;
  };
  std::vector<Piece> pieces;
  std::vector<std::pair<std::string, DeclP>> requires_;
  std::vector<std::pair<Module*, DeclP>> taken[4];
  for (auto& m : project.modules) {
    std::vector<DeclP> kept;
    for (DeclP& d : m->decls) {
      if (d->kind != DK::Target) {
        kept.push_back(std::move(d));
        continue;
      }
      int at = ours.count(m.get()) == 0 ? -1 : layer(*m, *d);
      if (at < 0) continue;
      project.cut = true;
      if (at == 2 && !cls.empty() && d->name == find_class(cls)->cut && project.section_note.empty()) {
        project.section_note = "`target " + d->name + "` in " + base_name(project.files[size_t(m->file)].path) + " stands for the whole " + cls + " class. Write `target " +
                               class_section(cls) + "` to say so (`molten fmt --sections`); `target " + d->name + "` then means that machine alone";
      }
      taken[at].emplace_back(m.get(), std::move(d));
    }
    m->decls = std::move(kept);
  }
  // Two blocks of all, or two groups, are no stronger than each other: one path set by both is an error, never file order.
  if (prof != nullptr || !of_class.empty()) group_conflicts(taken[0], taken[1], diags);
  static const char* const layer_names[] = {"all", "group", "class", "machine"};
  for (int at = 0; at < 4; at += 1) {
    for (auto& [module, d] : taken[at]) {
      const std::string name = section_label(*d);
      if (std::find(project.sections.begin(), project.sections.end(), name) == project.sections.end()) {
        project.sections.push_back(name);
        SectionUse use{layer_names[at], name, "", {}};
        if (at < 2) {
          use.filter = d->name == "where" ? d->filter : group_filter(d->name);
          std::map<std::string, std::string> read;
          // A class played alone has no one machine's facts to show.
          if (prof != nullptr) scope_reaches(d->name, d->filter, *prof, &read);
          use.facts.assign(read.begin(), read.end());
        }
        project.layers.push_back(use);
      }
      for (DeclP& piece : d->members) {
        if (piece->kind == DK::Fix) fixes.emplace_back(name, std::move(piece));
        else if (piece->kind == DK::Require) requires_.emplace_back(name, std::move(piece));
        else pieces.push_back({module, std::move(piece), From{name, layer_names[at]}});
      }
    }
  }
  for (auto& [module, piece, from] : pieces) {
    if (piece->kind == DK::Kind || piece->kind == DK::State || piece->kind == DK::Screen) {
      Decl* base = find_base(project, *piece);
      if (piece->whole) project.parts.push_back({piece->name, from.section, from.layer, piece->span, true});
      // A `need` piece is an interface: its part keeps its fields, though a whole cut is otherwise a design of its own.
      if (base != nullptr && piece->whole && (base->need || (base->group != 0 && base->group_need))) same_shape(*base, *piece, base->name, diags);
      if (base != nullptr && piece->whole) {
        // A whole cut lives where it's written, so a cut can bring its pieces into one module.
        for (auto& m : project.modules) {
          auto same = [&](const DeclP& d) { return d.get() == base; };
          m->decls.erase(std::remove_if(m->decls.begin(), m->decls.end(), same), m->decls.end());
        }
        module->decls.push_back(std::move(piece));
      } else if (base != nullptr) {
        merge_cut(project, *base, *piece, from, diags);
      } else if (piece->whole) {
        // A piece only this target has.
        module->decls.push_back(std::move(piece));
      } else {
        diags.add(Code::MOL0508, piece->span, "there's no such piece to cut: `" + piece->name + "`");
      }
      continue;
    }
    // A new or replacing piece at module level. A name stays one thing.
    bool placed = false;
    project.parts.push_back({piece->name, from.section, from.layer, piece->span, false});
    for (DeclP& k : module->decls) {
      if (k->name == piece->name && (k->kind == piece->kind || (k->stub && piece->kind == DK::Fn))) {
        same_shape(*k, *piece, k->name, diags);
        k = std::move(piece);
        placed = true;
        break;
      }
    }
    if (!placed) module->decls.push_back(std::move(piece));
  }
  for (auto& [section, f] : fixes) {
    if (is_generate(*f)) fix_generate(project, *f, section, diags);
    else apply_fix(project, *f, diags);
  }
  // A `require` holds once every layer has applied, so a machine's section can cut what the game must keep.
  for (auto& [section, r] : requires_) {
    if (declares(project, r->name)) continue;
    std::string who = prof != nullptr ? prof->label + "'s build" : "this build";
    std::string own = prof != nullptr ? ", or give it its own in `target " + prof->id + "`" : "";
    diags.add(Code::MOL0521, r->span, "`target " + section + "` requires `" + r->name + "`, and " + who + " has none: declare it for every target the section reaches" + own);
  }
  // A cut that replaces pieces starts from them, so what the full game shows no longer applies.
  bool whole = false;
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) whole = whole || d->whole;
  }
  if (whole) {
    for (auto& m : project.modules) {
      m->decls.erase(std::remove_if(m->decls.begin(), m->decls.end(), [](const DeclP& d) { return d->kind == DK::Entry; }), m->decls.end());
    }
  }
}

std::vector<std::string> targets_in(const Project& project) {
  std::vector<std::string> out;
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind != DK::Target) continue;
      // A group or filter is played through each target it reaches, as their builds would take it.
      std::vector<std::string> names;
      if (is_group(d->name) || d->name == "where") {
        for (const TargetProfile& t : target_list().targets) {
          if (scope_reaches(d->name, d->filter, t)) names.push_back(t.id);
        }
      } else {
        names.push_back(d->name);
      }
      for (const std::string& name : names) {
        if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
      }
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace molten
