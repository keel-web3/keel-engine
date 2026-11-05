// The UI layer (M17): what both lowerings share. A game is on the layer when it declares a `theme` or a screen says where
// it goes (`on screen`, `on world`, `on panel`) or holds a widget, a `style` or an `on` input. A game that does none of
// these lowers exactly as it did before the layer, byte for byte.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"
#include "project.hpp"

namespace molten {

// The layer's runtime: molten_ui.hpp, and its JS twin (spliced into molten.js). Same pixels from both.
extern const char* const kUiHeader;
extern const char* const kUiJs;
extern const char* const kUiFontDigest;
// The browser page's half: the layer's canvas over the view, its paint and its input (spliced into index.html).
extern const char* const kUiPageJs;

bool on_ui_layer(const Project& project);
const Decl* ui_theme(const Project& project);

// The node type a member lowers to (mol_ui's Type enum spelled in capitals, as both runtimes name them), or "" for none.
std::string ui_type(const Decl& m);
// One member's own id part: the widget's name if written, else its type and place among its parent's members.
std::string ui_part(const Decl& m, size_t index);
// 0..8, mol_ui's Anchor: middle when unsaid.
int ui_anchor(const std::string& word);
// mol_ui's Theme key index for a style name, or -1.
int ui_key(const std::string& name);
// mol_ui's Input for an `on` line's input name.
int ui_input(const std::string& name);

// What a class keeps of the UI layer, for `molten support`: its nearest form (vector text and the whole layer on a machine
// that draws, a tile font on tiles-8 and tiles-16, a bitmap font on early-3d) and what it drops.
std::string ui_support_json(const std::string& cls);

// The runtimes as a game gets them: with a UI kit (M18) or, for any other game, M17's bytes (the kit's marks taken out).
std::string ui_header(bool kit);
std::string ui_js(bool kit);
std::string ui_page_js(bool kit);
// The game's theme names a UI kit (M18): `kit = FAMILY`.
bool on_ui_kit(const Project& project);
// A whole literal's value (0x, 0b, 0o and _ as Molten writes them), or -1.
int64_t ui_int(const std::string& spelling);

// The UI kit (M18, ui_kit_tool.cpp). A theme's `kit`, `seed` and `version`, with its theme values over the layer's defaults.
struct KitPlan {
  bool on = false, pinned = false;
  int family = 0, version = 1;
  uint32_t seed = 0;
  int64_t theme[19] = {};
  const Decl* decl = nullptr;          // the `kit` line
  const Decl* version_decl = nullptr;  // the `version` line, when written
};
KitPlan kit_plan(const Decl* theme);
KitPlan kit_plan(const Project& project);
// The lowerings' call that hands the layer its kit: C++ makes it at start (ui_kit.hpp is in molten_ui.hpp), TS gets it
// made (its ints and digest). "" for a theme with no kit.
std::string ui_kit_call_cpp(const Decl& theme);
std::string ui_kit_call_ts(const Decl& theme);
// MOL0807 for the kit's version against packages/ui's generators.json.
void check_ui_kit(Project& project, Diagnostics& diags);
// A kit's previews in the cache (KEEL_KITS_DIR, else ~/.keel/kits), by its key.
struct KitPiece {
  std::string name, kind, digest, png;
};
struct KitCache {
  bool hit = false;
  std::string dir, json, sheet;
  std::vector<KitPiece> pieces;
};
// The game's kit in the cache: kit_paths says where without drawing, kit_cache draws what isn't there (hit when nothing was).
KitCache kit_paths(const Project& project);
KitCache kit_cache(const Project& project);
// The recipe's own thumbnail for `molten assets`, made once a version. `made` says whether this call drew it.
std::string recipe_thumbnail_path(int version);
std::string recipe_thumbnail(int version, bool& made);
// `support`'s inputs for the game's kit (empty when it has none), and its `kit` field for a class.
std::vector<int64_t> kit_support_inputs(const Project& project);
std::string ui_kit_support_json(const std::string& cls, const std::vector<int64_t>& inputs);

// game.cpp's run main, with the layer's pieces put in for a game on the layer (or taken out for any other).
std::string ui_run_main(const std::string& run_main, bool on_layer);

}  // namespace molten
