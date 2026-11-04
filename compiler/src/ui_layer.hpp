// The UI layer (M17): what both lowerings share. A game is on the layer when it declares a `theme` or a screen says where
// it goes (`on screen`, `on world`, `on panel`) or holds a widget, a `style` or an `on` input. A game that does none of
// these lowers exactly as it did before the layer, byte for byte.
#pragma once
#include <string>

#include "ast.hpp"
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

// game.cpp's run main, with the layer's pieces put in for a game on the layer (or taken out for any other).
std::string ui_run_main(const std::string& run_main, bool on_layer);

}  // namespace molten
