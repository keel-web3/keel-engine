#define main molten_run_main
#include "game.cpp"
#undef main
#include <cassert>
#include <cstring>
#include <iostream>

int main() {
  using namespace molten_game;
  Game game;
  the_game = &game;
  new_game(game, 1);
  space::ship::ShipNew n{};
  n.id.handle = 42;
  n.seed = 1;
  space::ship::spawn_Ship(game.w.space_ship_Ships, n);
  const std::string first = keel_objects();
  assert(first == keel_objects());
  assert(first.find("\"parent\": \"Ship#42\"") != std::string::npos);
  assert(first.find("\"asset\": \"part:ship.wing\"") != std::string::npos);
  const auto parts = mol_scene::parts(0, 0);
  assert(!parts.empty());
  assert(std::all_of(parts.begin(), parts.end(), [](const auto& p) { return p.part.art.empty() && p.part.size == 0; }));
  const auto it = std::find_if(parts.begin(), parts.end(), [](const auto& p) { return p.part.index >= 0; });
  assert(it != parts.end());
  const std::string id = mol_scene::part_id("Ship#42", it->art, it->part);
  int kind = -1;
  long long row = -1;
  const char* said = nullptr;
  assert(keel_object_find(id.c_str(), &kind, &row, &said) && kind == 0 && row == 0);
  assert(std::string(said) == mol_scene::part_json("Ship#42", *it));
  const std::string reply = said;
  mol::JsonReader reader(reply);
  const mol::Json found = reader.value();
  assert(!reader.bad && found.at("parent").text == "Ship#42");
  assert(found.at("path").text == it->part.path && found.at("index").whole() == it->part.index);
  assert(found.at("number").whole() == it->part.number && found.at("partParent").whole() == it->part.parent);
  assert(found.at("recipe").text == "recipe:ship" && found.at("asset").text == "part:ship." + it->part.base);
  assert(found.at("tags").items.size() == it->part.tags.size());
  assert(keel_object_find("Ship#42", &kind, &row, &said) && kind == 0 && row == 0);
  keel_view_only(kind, row);
  assert(mol_view::hide_kind == kind && mol_view::hide_row == 0 && mol_view::hide_others);
  keel_view_hide(-1, -1);
  auto& ships = game.w.space_ship_Ships;
  assert(it->part.number >= 0 && size_t(it->part.number) < ships.data_damage[0].parts.size());
  ships.parts[0] = space::damage::lost(ships.data_damage[0], ships.parts[0], it->part.number);
  assert(space::damage::state_of(ships.parts[0], it->part.number) == space::damage::OFF);
  assert(keel_object_find(id.c_str(), &kind, &row, &said));
  assert(std::string(said).find("\"destroyed\": null") != std::string::npos);
  const std::string worn = keel_objects();
  auto& identity = game.w.space_ship_Ships.design[0];
  identity = space::hull::ship_recipe{2, space::ships::ShipRole::freighter, 1}.identity();
  const std::string changed = keel_objects();
  assert(changed != worn);
  assert(changed == keel_objects());
  assert(changed.find("\"destroyed\": null") != std::string::npos);
  std::cout << "runtime part checks passed\n";
}
