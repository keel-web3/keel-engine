// `molten assets ENTRY --json`: what the editor's asset browser lists, as molten-assets@1. [EU]
// Each asset has a stable id, its kind, where it's written (file:line) and a thumbnail path:
//   recipe:NAME          the game's recipes                       thumbnail: `molten see NAME`, iso
//   part:RECIPE.PART     each part of those                       thumbnail: `molten see RECIPE.PART`
//   generator:MOD:NAME   the catalog's generators (generators.json) no thumbnail: they draw in the browser
//   ui-recipe:MOD:NAME   the catalog's UI recipes (category "ui")   thumbnail: each family at seed 0, in the kit cache
//   kit:theme, kit:PIECE the theme's UI kit (M18) and each piece    thumbnail: its sheet and each piece's PNG, by the kit's key
//   file:PATH            each `part = file "..."`, molten.json's assets folder and the level: a .png is its own thumbnail;
//                        an imported file (a FILE.import.json beside it) has "import": its kind, settings, per-class
//                        outcomes and freshness, and its import's thumbnail. Sidecars themselves aren't listed
//   thing:KIND:KEY       the level's placed things                 thumbnail: their kind's `art` recipe
//   gen:ID, region:NAME  the level's generators and regions
//   camera:NAME          the game's cameras (M16), each with its molten-cameras@1 entry no thumbnail: `cam use NAME`
// Thumbnails are drawn lazily: a list only says where each one goes and whether it's there. `--thumbnail ID` draws that
// one into the cache (KEEL_THUMBS_DIR, else ~/.keel/thumbs), named by the id and a hash of the game's source, so an edit
// makes a new one and never shows a stale picture.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>

#include "cameras.hpp"
#include "check.hpp"
#include "format.hpp"
#include "import.hpp"
#include "json.hpp"
#include "level.hpp"
#include "project_file.hpp"
#include "tools.hpp"
#include "ui_layer.hpp"

namespace molten {

namespace fs = std::filesystem;

namespace {

uint64_t fnv(const std::string& s, uint64_t h = 1469598103934665603ull) {
  for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
  return h;
}

std::string hex(uint64_t v) {
  char b[17];
  std::snprintf(b, sizeof(b), "%016llx", (unsigned long long)v);
  return b;
}

std::string thumbs_dir() {
  const char* env = std::getenv("KEEL_THUMBS_DIR");
  if (env != nullptr && *env != 0) return env;
  const char* home = std::getenv("HOME");
  return (fs::path(home != nullptr ? home : ".") / ".keel" / "thumbs").string();
}

struct Asset {
  std::string id, kind, name, span;
  std::string see;    // The path `molten see` draws for its thumbnail, or empty.
  std::string thumb;  // The thumbnail's path, or empty for none.
  std::string why;    // Why there's none, when there isn't.
  std::string extra;  // More JSON fields, each with a leading comma.
};

// A recipe's path with a value for each argument that has no default: its low end, else 1.
std::string recipe_call(const Decl& r) {
  std::string args;
  for (const Param& p : r.params) {
    if (p.fallback) continue;
    args += (args.empty() ? "" : ", ") + p.name + ": " + (p.low ? format_expr(*p.low) : std::string("1"));
  }
  return args.empty() ? r.name : r.name + "(" + args + ")";
}

std::string safe_name(const std::string& id) {
  std::string out;
  for (char c : id) out += std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' ? c : '_';
  return out;
}

std::string rel(const fs::path& p, const fs::path& base) {
  std::error_code ec;
  fs::path r = fs::relative(p, base, ec);
  return ec || r.empty() ? p.string() : r.generic_string();
}

}  // namespace

int run_assets(const Args& a) {
  if (!a.bad.empty() || a.plain.size() > 1) return usage("assets takes an entry .mol (or molten.json's), --thumbnail ID and --json", a.json);
  std::string entry = a.plain.empty() ? "" : a.plain[0];
  ProjectFile pf = find_project_file(entry.empty() ? "." : entry);
  if (entry.empty() && pf.found && pf.error.empty()) entry = pf.entry;
  if (entry.empty()) return usage("assets takes an entry .mol, or runs where a molten.json names one", a.json);
  Project project;
  Diagnostics diags;
  if (load_project({entry}, project, diags)) check_project(project, diags);
  auto items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  std::error_code ec;
  const fs::path base = fs::absolute(entry, ec).parent_path();
  // The game's source, hashed: a thumbnail is named by it, so one drawn from older source is never shown.
  uint64_t source = fnv("molten-assets@1");
  for (const SourceFile& f : project.files) source = fnv(f.text, fnv(f.path, source));
  const std::string dir = thumbs_dir();
  auto thumb_for = [&](const std::string& id) { return (fs::path(dir) / (safe_name(id) + "-" + hex(fnv(id, source)).substr(0, 12) + ".png")).string(); };
  auto where = [&](const Decl& d) { return rel(project.files[size_t(d.span.file)].path, base) + ":" + std::to_string(d.span.line); };

  std::vector<Asset> out;
  std::map<std::string, std::string> recipe_thumb;  // Recipe name to its asset's id.
  std::vector<std::pair<std::string, std::string>> file_parts;  // Path, span.
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind != DK::Recipe) continue;
      Asset r;
      r.id = "recipe:" + d->name, r.kind = "recipe", r.name = d->name, r.span = where(*d);
      r.see = recipe_call(*d), r.thumb = thumb_for(r.id);
      std::string params;
      for (const Param& p : d->params) params += (params.empty() ? "" : ",") + json_string(p.name);
      r.extra = ",\"module\":" + json_string(m->name) + ",\"params\":[" + params + "]";
      recipe_thumb[d->name] = r.id;
      const size_t at = out.size();
      out.push_back(r);
      bool drawn = false;           // A part the recipe draws itself.
      std::string imported_thumb;   // Else its first imported file's thumbnail (a model placed as a level thing).
      for (const DeclP& p : d->members) {
        if (p->kind != DK::Part) continue;
        Asset part;
        part.id = "part:" + d->name + "." + p->name, part.kind = "part", part.name = p->name, part.span = where(*p);
        part.extra = ",\"recipe\":" + json_string(d->name);
        if (p->value) {
          part.see = recipe_call(*d) + "." + p->name, part.thumb = thumb_for(part.id);
          drawn = true;
        } else {
          std::string file = p->label.size() >= 2 ? p->label.substr(1, p->label.size() - 2) : p->label;
          fs::path on_disk = fs::path(project.files[size_t(p->span.file)].path).parent_path() / file;
          file_parts.emplace_back(rel(on_disk, base), part.span);
          part.extra += ",\"file\":" + json_string(file_parts.back().first);
          ImportView imported = import_view(on_disk.string());
          if (imported.found && !imported.thumbnail.empty()) {
            part.see = "import:" + on_disk.string(), part.thumb = imported.thumbnail;
            if (imported_thumb.empty()) imported_thumb = on_disk.string();
          } else {
            part.why = "a file part is drawn by what reads " + file + ": its file:" + file_parts.back().first + " asset";
          }
        }
        out.push_back(part);
      }
      if (!drawn && !imported_thumb.empty()) out[at].see = "import:" + imported_thumb, out[at].thumb = import_view(imported_thumb).thumbnail;
    }
  }
  // The game's cameras (M16): no thumbnail, the editor previews through one with `cam use`.
  for (const CamPlan& c : camera_plan(project, nullptr).cams) {
    Asset x;
    x.id = "camera:" + c.name, x.kind = "camera", x.name = c.name, x.span = where(*c.decl);
    x.why = "a camera is previewed by looking through it: the link's `cam use " + c.name + "`";
    x.extra = ",\"camera\":" + camera_json(c);
    out.push_back(x);
  }
  Palette pal = level_palette(entry);
  for (const GenInfo& g : pal.gens) {
    Asset x;
    x.id = "generator:" + g.id, x.kind = "generator", x.name = g.name;
    int line = 1;
    std::string text = read_file(g.manifest);
    size_t at = text.find("\"name\": \"" + g.name + "\"");
    if (at == std::string::npos) at = text.find("\"name\":\"" + g.name + "\"");
    if (at != std::string::npos) line = 1 + int(std::count(text.begin(), text.begin() + long(at), '\n'));
    x.span = g.manifest + ":" + std::to_string(line);
    x.why = "a catalog generator draws in the browser, where the editor previews it";
    x.extra = ",\"module\":" + json_string(g.module) + ",\"version\":" + json_string(g.version) + ",\"category\":" + json_string(g.category);
    out.push_back(x);
  }
  // UI recipes (M18): each catalog recipe of category "ui", its thumbnail each family at seed 0; the game's kit, its sheet and
  // each piece, drawn into the kit cache by its key.
  for (const GenInfo& g : pal.ui) {
    Asset x;
    x.id = "ui-recipe:" + g.id, x.kind = "ui-recipe", x.name = g.name, x.span = g.manifest + ":1";
    const int v = std::atoi(g.version.c_str());
    x.see = "kit-recipe:" + std::to_string(v), x.thumb = recipe_thumbnail_path(v);
    x.extra = ",\"module\":" + json_string(g.module) + ",\"version\":" + json_string(g.version) + ",\"category\":\"ui\"";
    out.push_back(x);
  }
  {
    const KitCache kit = kit_paths(project);
    const KitPlan plan = kit_plan(project);
    if (!kit.dir.empty()) {
      const std::string span = where(*plan.decl);
      Asset x;
      x.id = "kit:theme", x.kind = "kit", x.name = "seed " + std::to_string(plan.seed), x.span = span, x.see = "kit:", x.thumb = kit.sheet;
      x.extra = ",\"dir\":" + json_string(kit.dir);
      out.push_back(x);
      for (const KitPiece& p : kit.pieces) {
        Asset y;
        y.id = "kit:" + p.name, y.kind = "kit-" + p.kind, y.name = p.name, y.span = span, y.see = "kit:", y.thumb = p.png;
        out.push_back(y);
      }
    }
  }
  // Files: each file part, the assets folder, and the level.
  std::map<std::string, std::string> files;
  for (const auto& [path, span] : file_parts) files.emplace(path, span);
  if (pf.found && pf.error.empty() && !pf.assets.empty() && fs::is_directory(pf.assets, ec)) {
    for (auto it = fs::recursive_directory_iterator(pf.assets, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
      if (ec) break;
      if (!it->is_regular_file(ec) || it->path().filename().string().rfind('.', 0) == 0) continue;
      files.emplace(rel(it->path(), base), rel(it->path(), base) + ":1");
    }
  }
  if (!project.level_path.empty()) files.emplace(rel(project.level_path, base), rel(project.level_path, base) + ":1");
  for (const auto& [path, span] : files) {
    if (is_import_sidecar(path)) continue;
    Asset f;
    f.id = "file:" + path, f.kind = "file", f.name = fs::path(path).filename().string(), f.span = span;
    fs::path on_disk = fs::path(path).is_absolute() ? fs::path(path) : base / path;
    std::string ext = fs::path(path).extension().string();
    ImportView imported = import_view(on_disk.string());
    if (imported.found) f.thumb = imported.thumbnail, f.why = imported.thumbnail.empty() ? imported.why : "";
    else if (ext == ".png" && fs::is_regular_file(on_disk, ec)) f.thumb = on_disk.string();
    else f.why = ext == ".png" ? "it isn't there" : "only a .png is its own thumbnail, or an imported file's: `molten import " + path + "`";
    f.extra = ",\"there\":" + std::string(fs::is_regular_file(on_disk, ec) ? "true" : "false");
    if (imported.found) f.extra += ",\"import\":" + imported.json, f.see = "import:" + on_disk.string();
    out.push_back(f);
  }
  // The level's things, generators and regions.
  if (!project.level_text.empty()) {
    LJ level;
    std::string why;
    if (parse_lj(project.level_text, level, why) && level.kind == LJ::Obj) {
      const std::string file = rel(project.level_path, base);
      std::map<std::string, std::string> art_of;  // Kind to its art recipe.
      for (const auto& m : project.modules)
        for (const DeclP& d : m->decls) {
          if (d->kind != DK::Kind) continue;
          for (const DeclP& mem : d->members) {
            if (mem->kind != DK::Art || !mem->value) continue;
            std::string call = format_expr(*mem->value);
            art_of.emplace(d->name, call.substr(0, call.find('(')));
          }
        }
      if (const LJ* things = level.find("things"))
        for (const LJ& t : things->items) {
          const LJ* kind = t.find("kind");
          const LJ* key = t.find("key");
          if (kind == nullptr || key == nullptr) continue;
          Asset x;
          std::string k = key->kind == LJ::Str ? key->text : write_lj(*key);
          x.id = "thing:" + kind->text + ":" + k, x.kind = "thing", x.name = kind->text + " " + k, x.span = file + ":" + std::to_string(t.line);
          auto art = art_of.find(kind->text);
          auto recipe = art == art_of.end() ? recipe_thumb.end() : recipe_thumb.find(art->second);
          if (recipe != recipe_thumb.end()) {
            x.thumb = thumb_for(recipe->second);
            for (const Asset& r : out)
              if (r.id == recipe->second) x.thumb = r.thumb;  // An imported model's, when its recipe draws one.
            x.extra = ",\"thumbnailOf\":" + json_string(recipe->second);
          } else {
            x.why = "kind " + kind->text + " has no `art` line that names one of the game's recipes";
          }
          x.extra += ",\"of\":" + json_string(kind->text) + ",\"key\":" + write_lj(*key);
          if (const LJ* at = t.find("at")) x.extra += ",\"at\":" + write_lj(*at);
          if (const LJ* locked = t.find("locked"); locked != nullptr && locked->yes) x.extra += ",\"locked\":true";
          out.push_back(x);
        }
      if (const LJ* gens = level.find("gens"))
        for (const LJ& g : gens->items) {
          const LJ* id = g.find("id");
          const LJ* gen = g.find("gen");
          if (id == nullptr || gen == nullptr) continue;
          Asset x;
          x.id = "gen:" + id->text, x.kind = "gen", x.name = id->text, x.span = file + ":" + std::to_string(g.line);
          x.why = gen->text.find(':') != std::string::npos ? "a catalog generator draws in the browser, where the editor previews it" : "its things are drawn by their kind's art";
          x.extra = ",\"gen\":" + json_string(gen->text);
          out.push_back(x);
        }
      if (const LJ* regions = level.find("regions"))
        for (const LJ& r : regions->items) {
          const LJ* name = r.find("name");
          if (name == nullptr) continue;
          Asset x;
          x.id = "region:" + name->text, x.kind = "region", x.name = name->text, x.span = file + ":" + std::to_string(r.line);
          x.why = "a region is drawn by the editor's map";
          out.push_back(x);
        }
    }
  }

  // --thumbnail ID: draw that one, if it isn't drawn yet.
  std::string wanted = a.opt("thumbnail");
  if (!wanted.empty()) {
    auto it = std::find_if(out.begin(), out.end(), [&](const Asset& x) { return x.id == wanted; });
    if (it == out.end()) return tool_error(Code::MOL0605, entry, "no asset has the id `" + wanted + "`: `molten assets " + entry + "` lists them", a.json);
    const Asset* from = &*it;
    // A thing's thumbnail is its kind's recipe's.
    if (it->kind == "thing" && !it->thumb.empty()) {
      size_t at = it->extra.find("\"thumbnailOf\":\"");
      std::string recipe = it->extra.substr(at + 15, it->extra.find('"', at + 15) - at - 15);
      from = &*std::find_if(out.begin(), out.end(), [&](const Asset& x) { return x.id == recipe; });
    }
    if (from->thumb.empty()) return tool_error(Code::MOL0605, entry, wanted + " has no thumbnail: " + it->why, a.json);
    bool made = false;
    std::string pixels;
    if (from->see.rfind("kit-recipe:", 0) == 0) {
      recipe_thumbnail(std::atoi(from->see.c_str() + 11), made);
    } else if (from->see == "kit:") {
      made = !kit_cache(project).hit;
    } else if (from->see.rfind("import:", 0) == 0) {
      // An imported file's thumbnail is its import's, made again into the cache if it isn't there.
      std::string png, error;
      if (!import_thumbnail(from->see.substr(7), png, made, error)) return tool_error(Code::MOL0605, entry, wanted + "'s thumbnail couldn't be made: " + error, a.json);
    } else if (!from->see.empty() && !fs::is_regular_file(from->thumb, ec)) {
      fs::create_directories(dir, ec);
      std::string error;
      if (!see_thumbnail(entry, from->see, from->thumb, pixels, error)) return tool_error(Code::MOL0605, entry, wanted + "'s thumbnail couldn't be drawn: " + error, a.json);
      made = true;
    }
    if (a.json) std::printf("{\"id\":%s,\"thumbnail\":%s,\"made\":%s%s}\n", json_string(wanted).c_str(), json_string(from->thumb).c_str(), made ? "true" : "false", pixels.empty() ? "" : (",\"pixels\":" + json_string(pixels)).c_str());
    else std::printf("%s%s\n", from->thumb.c_str(), made ? " (drawn)" : "");
    return 0;
  }

  if (!a.json) {
    for (const Asset& x : out) std::printf("%-10s %-32s %s%s\n", x.kind.c_str(), x.id.c_str(), x.span.c_str(), x.thumb.empty() ? "" : fs::is_regular_file(x.thumb, ec) ? "  [thumbnail]" : "  [thumbnail not drawn]");
    return 0;
  }
  std::string list;
  for (const Asset& x : out) {
    list += std::string(list.empty() ? "\n" : ",\n") + "{\"id\":" + json_string(x.id) + ",\"kind\":" + json_string(x.kind) + ",\"name\":" + json_string(x.name) + ",\"span\":" + json_string(x.span);
    if (x.thumb.empty()) list += ",\"thumbnail\":null,\"why\":" + json_string(x.why);
    else list += ",\"thumbnail\":" + json_string(x.thumb) + ",\"ready\":" + (fs::is_regular_file(x.thumb, ec) ? "true" : "false");
    list += x.extra + "}";
  }
  std::string problems;
  for (const std::string& p : pal.problems) problems += (problems.empty() ? "" : ",") + json_string(p);
  std::printf("{\"schema\":\"molten-assets@1\",\"entry\":%s,\"thumbs\":%s,\"catalog\":%s,\"assets\":[%s],\"problems\":[%s]}\n", json_string(entry).c_str(), json_string(dir).c_str(), pal.catalog.empty() ? "null" : json_string(pal.catalog).c_str(), list.c_str(), problems.c_str());
  return 0;
}

}  // namespace molten
