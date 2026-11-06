// What a build holds. A walk from its entry over what the checker resolved, so a piece nothing reaches
// can't reach the output on any target.
#include <algorithm>
#include <iterator>

#include "lower_cpp.hpp"
#include "project.hpp"
#include "types.hpp"

namespace molten {

namespace {

class Walk {
 public:
  explicit Walk(Reached& out) : out_(out) {}

  void type(const Type* t) {
    if (t == nullptr) return;
    if (t->elem != nullptr) type(t->elem);
    if (t->decl != nullptr) decl(*t->decl);
  }

  void expr(const Expr* e) {
    if (e == nullptr) return;
    type(e->type);
    if (e->decl != nullptr) decl(*e->decl);
    for (const ExprP& k : e->kids) expr(k.get());
    for (const ExprP& k : e->parts) expr(k.get());
  }

  void block(const Block& b) {
    for (const StmtP& s : b.stmts) stmt(*s);
  }

  void stmt(const Stmt& s) {
    if (s.kind == SK::Lose) decl(*s.wear);
    if (s.kind == SK::Spawn && s.event != nullptr) decl(*s.event);
    expr(s.a.get());
    expr(s.b.get());
    block(s.then_block);
    block(s.else_block);
    for (const FieldInit& f : s.fields) expr(f.value.get());
  }

  void part(const Decl& m) {
    expr(m.key.get());
    expr(m.value.get());
    expr(m.target.get());
    for (const FieldInit& f : m.fields) expr(f.value.get());
  }

  // A recipe without its parts: what a part alone still needs, since identity always runs.
  void shell(const Decl& d) {
    out_.keep.insert(&d);
    for (const Param& p : d.params) {
      type(p.resolved);
      expr(p.fallback.get());
    }
    for (const DeclP& m : d.members) {
      if (m->kind == DK::Identity) {
        type(m->vtype);
        expr(m->value.get());
      }
    }
  }

  void decl(const Decl& d) {
    if (!seen_.insert(&d).second) return;
    if (d.kind == DK::Recipe) {
      shell(d);
      if (out_.parts.count(&d) != 0 && !whole_.count(&d)) return;
      for (const DeclP& m : d.members) {
        if (m->kind == DK::Part) part(*m);
        if (m->kind == DK::Level) expr(m->value.get());
      }
      return;
    }
    out_.keep.insert(&d);
    for (const Param& p : d.params) type(p.resolved);
    type(d.vtype);
    expr(d.value.get());
    expr(d.at.get());
    expr(d.cond.get());
    expr(d.every.get());
    expr(d.else_value.get());
    block(d.body);
    for (const FieldInit& f : d.fields) expr(f.value.get());
    for (const DeclP& m : d.members) decl(*m);
  }

  // Only the parts this `show` asks for.
  void entry(Decl& d) {
    Decl& recipe = *d.entry_recipe;
    for (Expr* a : d.entry_args) expr(a);
    for (size_t i = 0; i < recipe.params.size(); i += 1) type(recipe.params[i].resolved);
    bool whole = d.entry_path.empty() && (d.entry_tail.empty() || d.entry_tail == "art");
    if (whole) {
      whole_.insert(&recipe);
      out_.parts.erase(&recipe);
      seen_.erase(&recipe);
      decl(recipe);
    } else {
      if (!whole_.count(&recipe)) out_.parts[&recipe];
      shell(recipe);
      const std::string want = d.entry_path.empty() ? std::string() : d.entry_path[0];
      for (const DeclP& m : recipe.members) {
        if (m->kind != DK::Part || want.empty()) continue;
        bool tagged = std::find(m->names.begin(), m->names.end(), want) != m->names.end();
        bool under = m->name == want || m->name.rfind(want + ".", 0) == 0;
        if (d.entry_tag ? tagged : under) {
          if (!whole_.count(&recipe)) out_.parts[&recipe].insert(m.get());
          part(*m);
        }
      }
    }
    if (d.entry_kind == nullptr) return;
    if (d.entry_tail.empty() && d.entry_path.empty()) decl(*d.entry_kind);
    if (d.entry_tail == "rule" || d.entry_tail == "var") {
      out_.keep.insert(d.entry_kind);
      out_.partial.insert(d.entry_kind);
      for (const DeclP& m : d.entry_kind->members) {
        if (m->name == d.entry_tail_name) decl(*m);
      }
    }
  }

  const std::set<const Decl*>& seen() const { return seen_; }

 private:
  Reached& out_;
  std::set<const Decl*> seen_;
  std::set<const Decl*> whole_;
};

}  // namespace

bool whole_game_entry(const Module& entry) {
  for (const auto& d : entry.decls) {
    if (d->kind != DK::Module && d->kind != DK::Use && d->kind != DK::Target && d->kind != DK::LevelFile) return false;
  }
  return true;
}

Reached reach_from(Project& project, Module& entry, bool all) {
  Reached out;
  out.entry = &entry;
  Walk walk(out);
  for (DeclP& d : entry.decls) out.entries = out.entries || d->kind == DK::Entry;
  for (DeclP& d : entry.decls) {
    if (d->kind == DK::Entry) {
      walk.entry(*d);
    } else if (!out.entries && d->kind != DK::Use && d->kind != DK::Module) {
      walk.decl(*d);
    }
  }
  for (auto& m : project.modules) for (DeclP& d : m->decls) if (d->behaviour) walk.decl(*d);
  // A cut is its own game, whatever file it's built from: its whole pieces are the roots.
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->whole) walk.decl(*d);
    }
  }
  if (all) {
    for (auto& m : project.modules) {
      for (DeclP& d : m->decls) {
        if (d->kind != DK::Use && d->kind != DK::Module && d->kind != DK::Entry) walk.decl(*d);
      }
    }
  }
  std::set<const Decl*> whole = walk.seen();
  for (auto it = out.partial.begin(); it != out.partial.end();) it = whole.count(*it) != 0 ? out.partial.erase(it) : std::next(it);
  return out;
}

// What a cut's build holds: what its whole pieces reach, and what each sheet a fix bakes reaches at build time.
std::set<const Decl*> reach_cut(Project& project) {
  Reached out;
  Walk walk(out);
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->whole) walk.decl(*d);
      if (d->kind != DK::Recipe) continue;
      for (const SpriteFix& s : project.sprites) {
        if (s.recipe == d->name) walk.decl(*d);
      }
    }
  }
  return walk.seen();
}

}  // namespace molten
