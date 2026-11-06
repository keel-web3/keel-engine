// The generated native Play reader, without a window. This is the same level_set/new_game path the desktop link uses.
#define main molten_run_main
#include "game.cpp"
#undef main
#include <iostream>
#include <fstream>
#include <sstream>

std::string attachment_json(const mol::Json& v) {
  if (v.kind == mol::Json::Null) return "null";
  if (v.kind == mol::Json::Bool) return v.yes ? "true" : "false";
  if (v.kind == mol::Json::Str) return mol::text_json(v.text);
  if (v.kind == mol::Json::Num) return v.text;
  std::string out;
  if (v.kind == mol::Json::Arr) {
    for (const auto& i : v.items) out += (out.empty() ? "" : ",") + attachment_json(i);
    return "[" + out + "]";
  }
  for (const auto& f : v.fields) out += (out.empty() ? "" : ",") + mol::text_json(f.first) + ":" + attachment_json(f.second);
  return "{" + out + "}";
}
int main() {
  using namespace molten_game;
  Game g;
  new_game(g, 7);
  for (std::string line; std::getline(std::cin, line);) {
    if (line == "schema") std::cout << attachment_json(behaviour_schema()) << '\n';
    else if (line == "snapshot") std::cout << game_snapshot(g) << '\n';
    else if (line == "tick") one_frame(g, {});
    else if (line.rfind("level ", 0) == 0) {
      std::ifstream input(line.substr(6), std::ios::binary);
      std::stringstream text; text << input.rdbuf();
      std::cout << "level:" << level_start(nullptr, text.str()) << '\n';
    } else if (line.rfind("reload ", 0) == 0) {
      std::ifstream input(line.substr(7), std::ios::binary);
      std::stringstream text; text << input.rdbuf();
      const std::string why = level_start(nullptr, text.str());
      std::cout << "reload:" << why << '\n';
      if (why.empty()) { level_text() = text.str(); g = Game{}; new_game(g, 7); }
    } else if (line == "tune") {
      const std::string request = "{\"to\":17,\"value\":{\"power\":7}}";
      mol::JsonReader reader(request);
      do_send(g.w, "tune", reader.value());
      settle(g.w);
    }
  }
}
