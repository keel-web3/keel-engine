// Build on Windows with a generated --play molten_tune.hpp to exercise the desktop save path.
#include "../../desktop/src/play_tape_io.hpp"
#include "molten_tune.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

void require(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }

int main(int argc, char** argv) {
  require(argc == 2, "give an owned test directory");
  const std::filesystem::path root(argv[1]);
  std::filesystem::create_directories(root);
  keel_tape::Tape tape;
  tape.seed = 4294967295u;
  tape.source = mol_tune::source;
  tape.render = std::string(64, 'b');
  tape.start = "[{\"frame\":0,\"set\":\"input.stick\",\"value\":1}]";
  tape.has_start = true;
  keel_tape::Pad pad; pad.buttons = 1; tape.pads.assign(3, pad);
  const auto path = root / "recorded tape.txt";
  require(keel_tape::save(path, keel_tape::write(tape)).empty(), "Windows tape save failed");
  tape.pads.push_back(pad);
  require(keel_tape::save(path, keel_tape::write(tape)).empty(), "Windows tape replacement failed");
  std::ifstream in(path, std::ios::binary);
  keel_tape::Tape read;
  require(keel_tape::read(in, read).empty() && read.seed == tape.seed && read.pads.size() == 4 && read.start == tape.start &&
          read.source == tape.source && read.render == tape.render, "saved Windows tape is wrong");
  const auto directory = root / "cannot overwrite directory";
  std::filesystem::create_directory(directory);
  require(!keel_tape::save(directory, keel_tape::write(tape)).empty() && std::filesystem::is_directory(directory), "directory replacement did not fail");
  for (const auto& item : std::filesystem::directory_iterator(root))
    require(item.path().filename().string().find(".tmp.") == std::string::npos, "temporary file was left behind");
  std::cout << "Windows generated source, tape save, replacement, read-back and failure cleanup pass\n";
}
