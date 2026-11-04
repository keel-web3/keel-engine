// The UI layer's pixels from C++, for checks.mjs to set beside the TS layer's (ui_shot.mjs). Built beside a game's
// `molten build --target cpp` files. Usage: ui_shot OUT.rgba W H [W H ...] -- [INPUT ...]
// It starts the world, builds the layer, plays each INPUT word into it (focus moves only: nothing is fired at the game),
// lets 600 ticks pass so a dialog has shown all it says, then paints each size and each world or panel screen at 240 rows,
// one after another into OUT. Its elements and ScreenDoc JSON go to stdout.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "molten_world.hpp"

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::vector<std::pair<int, int>> sizes;
  std::vector<std::string> inputs;
  int i = 2;
  for (; i + 1 < argc && std::strcmp(argv[i], "--") != 0; i += 2) sizes.emplace_back(std::atoi(argv[i]), std::atoi(argv[i + 1]));
  for (i += 1; i < argc; i += 1) inputs.push_back(argv[i]);
  static molten_world::World w;
  molten_world::start(w);
  mol_ui::Layer ui;
  molten_world::draw_ui(w, ui);
  for (const std::string& in : inputs) {
    ui.route(mol_ui::input_of(in));
    molten_world::draw_ui(w, ui);
  }
  for (int t = 0; t < 600; t += 1) ui.tick();
  molten_world::draw_ui(w, ui);
  FILE* out = std::fopen(argv[1], "wb");
  for (const auto& [width, height] : sizes) {
    mol_ui::Image img;
    img.size(width, height);
    ui.draw(img);
    std::fwrite(img.px.data(), 1, img.px.size(), out);
  }
  for (const mol_ui::Screen& s : ui.screens) {
    if (s.target == mol_ui::ON_SCREEN) continue;
    mol_ui::Image img;
    if (ui.draw_panel(s.name, img, 240)) std::fwrite(img.px.data(), 1, img.px.size(), out);
  }
  std::fclose(out);
  std::printf("%s\n%s\n", ui.elements_json().c_str(), ui.doc_json().c_str());
}
