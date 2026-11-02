// Applying a target: its cuts replace pieces, its fixes change what they name, and every other target's block goes.
// This runs on the syntax tree before checking, so a cut is checked as what it becomes, and every lowering sees one game.
#include "target.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "format.hpp"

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

void merge_cut(Decl& base, Decl& cut) {
  for (DeclP& m : cut.members) {
    bool replaced = false;
    for (size_t i = 0; i < base.members.size(); i += 1) {
      if (!same_slot(*base.members[i], *m)) continue;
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
void set_active_fix(const std::string& name) { overlay() = name; }
const std::string& active_fix() { return overlay(); }
const std::string& active_target() { return active(); }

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
  // Blocks come off first, so a cut can find what it cuts in any module.
  std::vector<DeclP> fixes;
  std::vector<std::pair<Module*, DeclP>> pieces;
  for (auto& m : project.modules) {
    std::vector<DeclP> kept;
    for (DeclP& d : m->decls) {
      if (d->kind != DK::Target) {
        kept.push_back(std::move(d));
        continue;
      }
      if ((d->name != target && d->name != overlay()) || ours.count(m.get()) == 0) continue;
      project.cut = true;
      for (DeclP& piece : d->members) {
        if (piece->kind == DK::Fix) fixes.push_back(std::move(piece));
        else pieces.emplace_back(m.get(), std::move(piece));
      }
    }
    m->decls = std::move(kept);
  }
  for (auto& [module, piece] : pieces) {
    if (piece->kind == DK::Kind || piece->kind == DK::State || piece->kind == DK::Screen) {
      Decl* base = find_base(project, *piece);
      if (base != nullptr && piece->whole) {
        // A whole cut lives where it's written, so a cut can bring its pieces into one module.
        for (auto& m : project.modules) {
          auto same = [&](const DeclP& d) { return d.get() == base; };
          m->decls.erase(std::remove_if(m->decls.begin(), m->decls.end(), same), m->decls.end());
        }
        module->decls.push_back(std::move(piece));
      } else if (base != nullptr) {
        merge_cut(*base, *piece);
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
    for (DeclP& k : module->decls) {
      if (k->name == piece->name && (k->kind == piece->kind || (k->stub && piece->kind == DK::Fn))) {
        k = std::move(piece);
        placed = true;
        break;
      }
    }
    if (!placed) module->decls.push_back(std::move(piece));
  }
  for (DeclP& f : fixes) apply_fix(project, *f, diags);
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
      if (d->kind == DK::Target && std::find(out.begin(), out.end(), d->name) == out.end()) out.push_back(d->name);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace molten
