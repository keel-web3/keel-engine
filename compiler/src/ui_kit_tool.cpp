// The UI kit (M18) in molten: a game's `theme { kit = FAMILY  seed = N  version = V }` read into the recipe's inputs, the
// lowering's call for it, MOL0807's version pins against packages/ui's generators.json, `molten ui kit` (each piece's
// digest and preview PNG, cached by the kit's key), the kit's assets and what each class keeps of it for `support`.
// The recipe itself is ui_kit.hpp, which molten_ui.hpp carries too.
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>

#include "../../native/media/include/keel/media.hpp"
#include "check.hpp"
#include "json.hpp"
#include "level.hpp"
#include "project_file.hpp"
#include "tools.hpp"
#include "ui_kit.hpp"
#include "ui_layer.hpp"

namespace molten {

namespace fs = std::filesystem;

namespace {

const int64_t kThemeDefaults[19] = {0xe8eef6, 0x93a1b5, 0x161d2a, 0x25324a, 0xffb347, 0x6fdc8c, 0xff6b6b, 0x3a4a66, 0xa0000000, 8, 12, 6, 2, 22, 34, 16, 0, 0, 0};
const char* const kRecipe = "keel/ui:kit";

int recipe_version(const std::string& text) {
  int version = 0;
  const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), version);
  return ec == std::errc{} && end == text.data() + text.size() && version > 0 ? version : 0;
}

int latest_version() {
  int v = 0;
  for (int x : mol_kit::kVersions) v = std::max(v, x);
  return v;
}

}  // namespace

KitPlan kit_plan(const Decl* theme) {
  KitPlan p;
  std::copy(std::begin(kThemeDefaults), std::end(kThemeDefaults), p.theme);
  p.version = latest_version();
  if (theme == nullptr) return p;
  for (const DeclP& m : theme->members) {
    const Expr* v = m->value.get();
    if (v == nullptr) continue;
    bool minus = false;
    if (v->kind == EK::Unary && v->text == "-" && !v->kids.empty()) minus = true, v = v->kids[0].get();
    if (m->name == "kit") {
      p.decl = m.get();
      p.family = v->kind == EK::Name ? mol_kit::family_of(v->text) : -1;
      p.on = p.family >= 0;
      continue;
    }
    if (v->kind != EK::Int) continue;
    const int64_t n = ui_int(v->text) * (minus ? -1 : 1);
    if (m->name == "seed") p.seed = uint32_t(n);
    else if (m->name == "version") p.version = n >= 1 && n <= std::numeric_limits<int>::max() ? int(n) : -1, p.pinned = true, p.version_decl = m.get();
    else if (ui_key(m->name) >= 0) p.theme[ui_key(m->name)] = n;
  }
  if (!p.on) p.family = 0;
  return p;
}

KitPlan kit_plan(const Project& project) { return kit_plan(ui_theme(project)); }

std::string ui_kit_call_cpp(const Decl& theme) {
  const KitPlan p = kit_plan(&theme);
  if (!p.on) return "";
  return "ui.kit_use(" + std::to_string(p.family) + ", " + std::to_string(p.seed) + "u, " + std::to_string(p.version) + ");  // the UI kit: keel/ui:kit, " +
         mol_kit::family_name(p.family) + ", seed " + std::to_string(p.seed) + ", version " + std::to_string(p.version);
}

std::string ui_kit_call_ts(const Decl& theme) {
  const KitPlan p = kit_plan(&theme);
  if (!p.on || !mol_kit::makes(p.version)) return "";
  const mol_kit::Kit k = mol_kit::make_kit(p.family, p.seed, p.version, p.theme);
  std::string ints;
  for (int64_t v : mol_kit::kit_ints(k)) ints += (ints.empty() ? "" : ",") + std::to_string(v);
  return "ui.kit_use([" + ints + "], '" + k.digest + "')  // the UI kit: keel/ui:kit, " + mol_kit::family_name(p.family) + ", seed " + std::to_string(p.seed) +
         ", version " + std::to_string(p.version) + ", made by molten (ui_kit.hpp)";
}

// MOL0807 for a kit: the version it builds at is the one it pins (else the catalog's), which must be one this molten makes,
// and, when the catalog has moved past it, one packages/ui's generators.json still keeps.
void check_ui_kit(Project& project, Diagnostics& diags) {
  const Decl* theme = ui_theme(project);
  const KitPlan p = kit_plan(theme);
  if (!p.on || p.version < 1) return;
  const Span at = p.version_decl != nullptr ? p.version_decl->span : p.decl->span;
  const std::string file = project.files[size_t(theme->span.file)].path;
  Palette pal = level_palette(file);
  const GenInfo* gen = nullptr;
  for (const GenInfo& g : pal.ui) {
    if (g.id == kRecipe) gen = &g;
  }
  std::string makes;
  for (int v : mol_kit::kVersions) makes += (makes.empty() ? "" : ", ") + std::to_string(v);
  if (gen == nullptr) {
    if (!mol_kit::makes(p.version)) diags.add(Code::MOL0807, at, "the theme's kit is keel/ui:kit version " + std::to_string(p.version) + ", and this molten makes version " + makes);
    return;
  }
  const int current = recipe_version(gen->version);
  const int want = p.pinned ? p.version : current;
  if (want == current) {
    if (!mol_kit::makes(current)) diags.add(Code::MOL0807, at, "the catalog's keel/ui:kit is version " + gen->version + ", and this molten makes version " + makes + ": build with a molten that makes it, or pin `version = " + std::to_string(latest_version()) + "`");
    return;
  }
  bool kept = false;
  for (const GenKept& k : gen->kept) kept = kept || recipe_version(k.version) == want;
  if (!kept || !mol_kit::makes(want)) {
    diags.add(Code::MOL0807, at, "the theme's kit is keel/ui:kit version " + std::to_string(want) + ", which neither the catalog (" + gen->version + ") nor " + gen->manifest + "'s \"kept\" has, so nothing can make it: `version = " + gen->version + "` moves it");
    return;
  }
  add_notice(Code::MOL0807, at, "the theme's kit is keel/ui:kit version " + std::to_string(want) + ", and " + gen->version + " is out: it builds as saved, and `version = " + gen->version + "` moves it (`molten ui kit --version " + gen->version + "` shows it first)", file);
}

// --- Previews: each piece drawn at the layer's own size (720 rows), into a PNG, and the kit's digest per piece. ---

namespace {

struct Picture {
  int w = 0, h = 0;
  std::vector<uint8_t> px;  // premultiplied RGBA, as mol_ui's Image
  Picture(int width, int height) : w(width), h(height), px(size_t(width) * size_t(height) * 4, 0) {}
  mol_kit::Box all() const { return {0, 0, w, h}; }
};

std::string png_of(const Picture& p) {
  keel::media::Image im;
  im.width = p.w, im.height = p.h;
  im.rgba.assign(p.px.size(), 0);
  for (size_t i = 0; i < p.px.size(); i += 4) {
    const int a = p.px[i + 3];
    if (a == 0) continue;
    for (int k = 0; k < 3; k += 1) im.rgba[i + size_t(k)] = uint8_t(std::min(255, (p.px[i + size_t(k)] * 255 + a / 2) / a));
    im.rgba[i + 3] = uint8_t(a);
  }
  const std::vector<uint8_t> bytes = keel::media::encode_png(im);
  return std::string(bytes.begin(), bytes.end());
}

// Where each piece is shown: its rect in a preview, the room round it for glow, shadow and the alert's icon.
struct Slot {
  int w, h;
};
Slot slot_of(int piece) {
  switch (piece) {
    case mol_kit::P_PANEL: case mol_kit::P_DIALOG: return {160, 96};
    case mol_kit::P_BUTTON: case mol_kit::P_BUTTON_FOCUS: case mol_kit::P_BUTTON_OFF: return {120, 36};
    case mol_kit::P_SLOT: case mol_kit::P_SLOT_FOCUS: return {64, 64};
    case mol_kit::P_BAR_TRACK: case mol_kit::P_BAR_FILL: case mol_kit::P_BAR_LOW: return {200, 26};
    case mol_kit::P_TOOLTIP: return {160, 40};
    case mol_kit::P_ALERT: return {200, 48};
    case mol_kit::P_KNOB: return {10, 48};
    default: return {160, 4};
  }
}
const int kRoom = 12;

struct Shown {
  std::string name, kind, digest, png;
  Picture pic{1, 1};
};

std::vector<Shown> previews(const mol_kit::Kit& k) {
  std::vector<Shown> out;
  mol_kit::Templates made;
  for (int p = 0; p < mol_kit::PIECES; p += 1) {
    const Slot s = slot_of(p);
    Picture pic(s.w + kRoom * 2, s.h + kRoom * 2);
    mol_kit::draw_piece(pic.px.data(), pic.w, pic.all(), k, made, p, kRoom, kRoom, s.w, s.h, k.theme, 1, 1);
    out.push_back({mol_kit::piece_name(p), p == mol_kit::P_DIVIDER ? "divider" : "frame", "", "", std::move(pic)});
  }
  const mol_kit::Ramps ramps = mol_kit::ramps_of(k.theme, k.family);
  for (const std::vector<mol_kit::Icon>* list : {&k.icons, &k.cursors}) {
    for (const mol_kit::Icon& ic : *list) {
      Picture pic(ic.size * 2 + 4, ic.size * 2 + 4);
      mol_kit::draw_icon(pic.px.data(), pic.w, pic.all(), 2, 2, ic, 2, ramps);
      const bool cursor = list == &k.cursors;
      out.push_back({std::string(cursor ? "cursor." : "icon.") + (cursor ? mol_kit::kCursorNames[ic.index] : mol_kit::kIconNames[ic.index]), cursor ? "cursor" : "icon", "", "", std::move(pic)});
    }
  }
  for (Shown& s : out) s.digest = mol_kit::hex64(mol_kit::fnv64(std::string(s.pic.px.begin(), s.pic.px.end())));
  return out;
}

// Every preview on one sheet, over the theme's deepest surface, in rows.
Picture sheet_of(const mol_kit::Kit& k, const std::vector<Shown>& shown, int width = 760) {
  int x = 8, y = 8, row = 0;
  std::vector<std::pair<int, int>> at;
  for (const Shown& s : shown) {
    if (x + s.pic.w > width - 8) x = 8, y += row + 8, row = 0;
    at.emplace_back(x, y);
    x += s.pic.w + 8, row = std::max(row, s.pic.h);
  }
  Picture out(width, y + row + 8);
  const uint32_t back = mol_kit::ramps_of(k.theme, k.family).s[0];
  for (size_t i = 0; i < out.px.size(); i += 4) out.px[i] = uint8_t(back >> 16), out.px[i + 1] = uint8_t(back >> 8), out.px[i + 2] = uint8_t(back), out.px[i + 3] = 255;
  for (size_t n = 0; n < shown.size(); n += 1) {
    const Picture& p = shown[n].pic;
    for (int yy = 0; yy < p.h; yy += 1) {
      for (int xx = 0; xx < p.w; xx += 1) {
        const uint8_t* s = &p.px[(size_t(yy) * size_t(p.w) + size_t(xx)) * 4];
        if (s[3] == 0) continue;
        uint8_t* d = &out.px[(size_t(at[n].second + yy) * size_t(out.w) + size_t(at[n].first + xx)) * 4];
        const int keep = 255 - s[3];
        for (int c = 0; c < 4; c += 1) d[c] = uint8_t(s[c] + (d[c] * keep + 127) / 255);
      }
    }
  }
  return out;
}

std::string kits_dir() {
  const char* env = std::getenv("KEEL_KITS_DIR");
  if (env != nullptr && *env != 0) return env;
  const char* home = std::getenv("HOME");
  return (fs::path(home != nullptr ? home : ".") / ".keel" / "kits").string();
}

std::string read_text(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

}  // namespace

// A kit in the cache, by its key: kit.json, index.txt (each piece's name, kind and digest), a PNG a piece and sheet.png.
// A kit already there (its kit.json the same bytes, every file present) is read back, not drawn again.
KitCache kit_cache(const mol_kit::Kit& k) {
  KitCache c;
  c.dir = (fs::path(kits_dir()) / k.key).string();
  c.json = mol_kit::kit_json(k);
  c.sheet = (fs::path(c.dir) / "sheet.png").string();
  std::error_code ec;
  const fs::path dir(c.dir);
  if (read_text(dir / "kit.json") == c.json && fs::is_regular_file(c.sheet, ec)) {
    std::istringstream index(read_text(dir / "index.txt"));
    for (std::string name, kind, digest; index >> name >> kind >> digest;) c.pieces.push_back({name, kind, digest, (dir / (name + ".png")).string()});
    bool all = c.pieces.size() == size_t(mol_kit::PIECES) + k.icons.size() + k.cursors.size();
    for (const KitPiece& p : c.pieces) all = all && fs::is_regular_file(p.png, ec);
    if (all) {
      c.hit = true;
      return c;
    }
    c.pieces.clear();
  }
  fs::create_directories(dir, ec);
  const std::vector<Shown> shown = previews(k);
  std::string index;
  for (const Shown& s : shown) {
    const std::string png = (dir / (s.name + ".png")).string();
    std::ofstream(png, std::ios::binary) << png_of(s.pic);
    c.pieces.push_back({s.name, s.kind, s.digest, png});
    index += s.name + " " + s.kind + " " + s.digest + "\n";
  }
  std::ofstream(c.sheet, std::ios::binary) << png_of(sheet_of(k, shown));
  std::ofstream(dir / "index.txt", std::ios::binary) << index;
  std::ofstream(dir / "kit.json", std::ios::binary) << c.json;  // last: it marks the entry whole
  return c;
}

// Where a game's kit is in the cache, without drawing it: its folder, sheet and each piece's PNG (no digests). Empty dir for
// a game with no kit, or one at a version this molten doesn't make.
KitCache kit_paths(const Project& project) {
  KitCache c;
  const KitPlan p = kit_plan(project);
  if (!p.on || !mol_kit::makes(p.version)) return c;
  const mol_kit::Kit k = mol_kit::make_kit(p.family, p.seed, p.version, p.theme);
  const fs::path dir = fs::path(kits_dir()) / k.key;
  c.dir = dir.string(), c.sheet = (dir / "sheet.png").string(), c.json = mol_kit::kit_json(k);
  auto add = [&](const std::string& name, const char* kind) { c.pieces.push_back({name, kind, "", (dir / (name + ".png")).string()}); };
  for (int i = 0; i < mol_kit::PIECES; i += 1) add(mol_kit::piece_name(i), i == mol_kit::P_DIVIDER ? "divider" : "frame");
  for (const mol_kit::Icon& ic : k.icons) add(std::string("icon.") + mol_kit::kIconNames[ic.index], "icon");
  for (const mol_kit::Icon& ic : k.cursors) add(std::string("cursor.") + mol_kit::kCursorNames[ic.index], "cursor");
  return c;
}

KitCache kit_cache(const Project& project) {
  const KitPlan p = kit_plan(project);
  if (!p.on || !mol_kit::makes(p.version)) return {};
  return kit_cache(mol_kit::make_kit(p.family, p.seed, p.version, p.theme));
}

// The recipe's own thumbnail: each family at seed 0 on the layer's default theme, a panel, buttons and a bar a row.
std::string recipe_thumbnail_path(int version) { return (fs::path(kits_dir()) / ("recipe-keel-ui-kit-" + std::to_string(version) + ".png")).string(); }

std::string recipe_thumbnail(int version, bool& made) {
  const fs::path file = recipe_thumbnail_path(version);
  std::error_code ec;
  made = false;
  if (fs::is_regular_file(file, ec)) return file.string();
  Picture out(560, 4 * 88 + 8);
  for (size_t i = 0; i < out.px.size(); i += 4) out.px[i] = 0x0d, out.px[i + 1] = 0x11, out.px[i + 2] = 0x19, out.px[i + 3] = 255;
  mol_kit::Templates made_t;
  for (int f = 0; f < mol_kit::FAMILIES; f += 1) {
    const mol_kit::Kit k = mol_kit::make_kit(f, 0, version, kThemeDefaults);
    const int y = 8 + f * 88;
    mol_kit::Templates t;
    mol_kit::draw_piece(out.px.data(), out.w, out.all(), k, t, mol_kit::P_PANEL, 12, y + 4, 140, 72, k.theme, 1, 1);
    mol_kit::draw_piece(out.px.data(), out.w, out.all(), k, t, mol_kit::P_BUTTON, 172, y + 8, 110, 30, k.theme, 1, 1);
    mol_kit::draw_piece(out.px.data(), out.w, out.all(), k, t, mol_kit::P_BUTTON_FOCUS, 172, y + 46, 110, 30, k.theme, 1, 1);
    mol_kit::draw_piece(out.px.data(), out.w, out.all(), k, t, mol_kit::P_BAR_TRACK, 302, y + 10, 160, 22, k.theme, 1, 1);
    mol_kit::draw_piece(out.px.data(), out.w, out.all(), k, t, mol_kit::P_BAR_FILL, 304, y + 12, 110, 18, k.theme, 1, 1);
    mol_kit::draw_piece(out.px.data(), out.w, out.all(), k, t, mol_kit::P_DIVIDER, 302, y + 52, 160, 0, k.theme, 1, 1);
    const mol_kit::Ramps r = mol_kit::ramps_of(k.theme, k.family);
    mol_kit::draw_icon(out.px.data(), out.w, out.all(), 482, y + 8, k.icons[0], 2, r);
  }
  fs::create_directories(file.parent_path(), ec);
  std::ofstream(file, std::ios::binary) << png_of(out);
  made = true;
  return file.string();
}

// --- What each class keeps of a kit, for `support`. ---

std::vector<int64_t> kit_support_inputs(const Project& project) {
  const KitPlan p = kit_plan(project);
  if (!p.on) return {};
  std::vector<int64_t> v = {p.family, int64_t(p.seed), p.version};
  v.insert(v.end(), std::begin(p.theme), std::end(p.theme));
  return v;
}

std::string ui_kit_support_json(const std::string& cls, const std::vector<int64_t>& in) {
  if (in.size() < 22 || !mol_kit::makes(int(in[2]))) return "";
  const mol_kit::Kit k = mol_kit::make_kit(int(in[0]), uint32_t(in[1]), int(in[2]), in.data() + 3);
  const std::string head = std::string("\"family\":\"") + mol_kit::family_name(k.family) + "\",\"seed\":" + std::to_string(k.seed) + ",\"version\":" + std::to_string(k.version) +
                           ",\"digest\":\"" + k.digest + "\"";
  if (cls == "tiles-8" || cls == "tiles-16") {
    // A frame as the tile machines take it: drawn once at its own cells with no glow, shadow or gradient, cut into tiles
    // of the grid and deduped. Its corners, edges and fill are tiles; the icons the widgets use are tiles too.
    const int g = cls == "tiles-8" ? 8 : 16;
    std::set<std::string> tiles;
    mol_kit::Kit flat = k;
    flat.frame.glow = 0, flat.frame.shadow = 0, flat.pixel = true;
    if (flat.fill == mol_kit::GRADIENT) flat.fill = mol_kit::SOLID;
    mol_kit::Templates made;
    auto cut = [&](const Picture& p) {
      for (int ty = 0; ty + g <= p.h; ty += g) {
        for (int tx = 0; tx + g <= p.w; tx += g) {
          std::string t;
          for (int y = 0; y < g; y += 1) t.append(reinterpret_cast<const char*>(&p.px[(size_t(ty + y) * size_t(p.w) + size_t(tx)) * 4]), size_t(g) * 4);
          tiles.insert(t);
        }
      }
    };
    std::string pieces;
    for (int piece : {mol_kit::P_PANEL, mol_kit::P_DIALOG, mol_kit::P_BUTTON, mol_kit::P_BUTTON_FOCUS, mol_kit::P_SLOT, mol_kit::P_SLOT_FOCUS, mol_kit::P_BAR_TRACK, mol_kit::P_BAR_FILL, mol_kit::P_ALERT}) {
      Picture p(g * 3, g * 3);
      mol_kit::draw_piece(p.px.data(), p.w, p.all(), flat, made, piece, 0, 0, g * 3, g * 3, k.theme, 1, 2);
      cut(p);
      pieces += std::string(pieces.empty() ? "" : ",") + "\"" + mol_kit::piece_name(piece) + "\"";
    }
    const mol_kit::Ramps r = mol_kit::ramps_of(k.theme, k.family);
    for (int icon : {5, 7}) {
      const int side = (k.icons[size_t(icon)].size + g - 1) / g * g;
      Picture p(side, side);
      mol_kit::draw_icon(p.px.data(), p.w, p.all(), 0, 0, k.icons[size_t(icon)], 1, r);
      cut(p);
    }
    return ",\"kit\":{\"form\":\"tiles\"," + head + ",\"grid\":" + std::to_string(g) + ",\"tiles\":" + std::to_string(tiles.size()) + ",\"pieces\":[" + pieces +
           "],\"keeps\":[\"frames as corner, edge and fill tiles\",\"bars\",\"the alert and play icons as tiles\"],"
           "\"drops\":[\"glow\",\"shadow\",\"gradient fills\",\"alpha\",\"dividers\",\"cursors\",\"colour beyond the palette\"],\"where\":\"the widgets the tile font keeps\",\"lowered\":false}";
  }
  if (cls == "early-3d") {
    return ",\"kit\":{\"form\":\"nine-slice\"," + head + ",\"bitmap\":\"each piece baked at one size (720 rows) into the bitmap font's page\","
           "\"keeps\":[\"frames\",\"fills\",\"dividers\",\"icons\"],\"drops\":[\"world\",\"panel\",\"cursors\",\"sizes beyond the baked one\"],\"lowered\":false}";
  }
  return ",\"kit\":{\"form\":\"nine-slice\"," + head + ",\"pieces\":" + std::to_string(mol_kit::PIECES) + ",\"icons\":" + std::to_string(k.icons.size()) +
         ",\"cursors\":" + std::to_string(k.cursors.size()) + ",\"crisp\":\"" +
         (k.pixel ? "templates at the kit's cell, scaled by a whole factor" : "templates made at the size they're drawn") + "\",\"keeps\":[\"all\"],\"drops\":[],\"lowered\":true}";
}

// --- `molten ui kit [ENTRY] [--family F] [--seed N] [--version V] [--json]`. ---

int run_ui(const Args& a) {
  if (a.plain.empty() || a.plain[0] != "kit" || a.plain.size() > 2 || !a.bad.empty())
    return usage("ui takes `kit [ENTRY] [--family F] [--seed N] [--version V] [--json]`", a.json);
  std::string entry = a.plain.size() > 1 ? a.plain[1] : "";
  if (entry.empty()) {
    ProjectFile pf = find_project_file(".");
    if (pf.found && pf.error.empty()) entry = pf.entry;
  }
  KitPlan p = kit_plan(nullptr);
  std::string current;
  if (!entry.empty()) {
    Project project;
    Diagnostics diags;
    if (load_project({entry}, project, diags)) check_project(project, diags);
    auto items = all_errors(project, diags);
    if (!items.empty()) return report(items, a.json, "error", false);
    p = kit_plan(project);
    if (!p.on && a.opt("family").empty()) return tool_error(Code::MOL1201, entry, "this game's theme names no kit: add `kit = clean` (or scifi, fantasy, pixel) and `seed = N` to it, or say --family", a.json);
  }
  Palette pal = level_palette(entry.empty() ? "." : entry);
  for (const GenInfo& g : pal.ui) {
    if (g.id == kRecipe) current = g.version;
  }
  if (!a.opt("family").empty()) {
    p.family = mol_kit::family_of(a.opt("family")), p.on = true;
    if (p.family < 0) return tool_error(Code::MOL1201, entry, "--family is clean, scifi, fantasy or pixel", a.json);
  }
  if (!a.opt("seed").empty()) {
    const int64_t s = ui_int(a.opt("seed"));
    if (s < 0 || s > 0xffffffffLL) return tool_error(Code::MOL1201, entry, "--seed is 0 to 4294967295", a.json);
    p.seed = uint32_t(s);
  }
  if (!a.opt("version").empty()) {
    const int64_t v = ui_int(a.opt("version"));
    if (v < 1 || v > std::numeric_limits<int>::max()) return tool_error(Code::MOL1201, entry, "--version is 1 to 2147483647", a.json);
    p.version = int(v), p.pinned = true;
  }
  else if (!p.pinned && !current.empty()) p.version = recipe_version(current);
  if (!mol_kit::makes(p.version)) {
    std::string makes;
    for (int v : mol_kit::kVersions) makes += (makes.empty() ? "" : ", ") + std::to_string(v);
    return tool_error(Code::MOL0807, entry, "keel/ui:kit version " + std::to_string(p.version) + " isn't one this molten makes (" + makes + ")", a.json);
  }
  const mol_kit::Kit k = mol_kit::make_kit(p.family, p.seed, p.version, p.theme);
  const KitCache c = kit_cache(k);
  if (!a.json) {
    std::printf("keel/ui:kit version %d%s, %s, seed %u: key %s, digest %s (%s)\n%s\n", k.version, p.pinned ? " (pinned)" : "", mol_kit::family_name(k.family), k.seed, k.key.c_str(), k.digest.c_str(),
                c.hit ? "cached" : "made", c.sheet.c_str());
    for (const KitPiece& x : c.pieces) std::printf("%-8s %-16s %s  %s\n", x.kind.c_str(), x.name.c_str(), x.digest.c_str(), x.png.c_str());
    return 0;
  }
  std::string pieces;
  for (const KitPiece& x : c.pieces) pieces += std::string(pieces.empty() ? "" : ",") + "{\"name\":" + json_string(x.name) + ",\"kind\":" + json_string(x.kind) + ",\"digest\":" + json_string(x.digest) + ",\"preview\":" + json_string(x.png) + "}";
  std::printf("{\"schema\":\"molten-ui-kit@1\",\"entry\":%s,\"recipe\":\"%s\",\"version\":%d,\"current\":%s,\"pinned\":%s,\"family\":\"%s\",\"seed\":%u,\"key\":\"%s\",\"digest\":\"%s\",\"cache\":\"%s\",\"dir\":%s,\"sheet\":%s,\"pieces\":[%s],\"kit\":%s}\n",
              entry.empty() ? "null" : json_string(entry).c_str(), kRecipe, k.version, current.empty() ? "null" : json_string(current).c_str(), p.pinned ? "true" : "false",
              mol_kit::family_name(k.family), k.seed, k.key.c_str(), k.digest.c_str(), c.hit ? "hit" : "made", json_string(c.dir).c_str(), json_string(c.sheet).c_str(), pieces.c_str(), c.json.c_str());
  return 0;
}

}  // namespace molten
