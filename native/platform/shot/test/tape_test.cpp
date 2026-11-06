#include "../../desktop/src/play_tape.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
int main() {
  keel_tape::Tape tape; tape.seed = 4294967295u; tape.source = std::string(64, 'a'); tape.render = std::string(64, 'b');
  keel_tape::Pad p; p.buttons = 7; p.left_x = 0.25f; tape.pads.assign(4, p);
  tape.taps[0].push_back({3, 4, 100, 80}); tape.tunes.emplace_back("ship.speed", "1.5");
  tape.has_start = tape.has_level = true; tape.start = "[]"; tape.level = "{\"level\":\"with spaces\"}\n";
  const std::string text = keel_tape::write(tape);
  keel_tape::Tape got; std::istringstream in(text); assert(keel_tape::read(in, got).empty());
  assert(got.seed == tape.seed && got.pads.size() == 4 && got.pads[0].buttons == 7 && got.pads[0].left_x == 0.25f);
  assert(got.taps[0][0].width == 100 && got.tunes == tape.tunes && got.start == tape.start && got.level == tape.level);
  assert(got.render == tape.render);
  assert(keel_tape::write(got) == text);
  std::istringstream state_tape(keel_tape::write(tape, false));
  keel_tape::Tape state; assert(keel_tape::read(state_tape, state, false).empty());
  assert(state.start == tape.start && state.level == tape.level && state.tunes.empty() && state.source.empty());
  tape.proof = false;
  std::istringstream unproven(keel_tape::write(tape, false));
  keel_tape::Tape unproven_state;
  assert(keel_tape::read(unproven, unproven_state, false).empty() && !unproven_state.proof);
  assert(unproven_state.tunes == tape.tunes);
  std::istringstream unproven_file(keel_tape::write(tape));
  keel_tape::Tape unproven_tape;
  assert(keel_tape::read(unproven_file, unproven_tape).empty() && !unproven_tape.proof);
  for (const std::string& bad : {std::string("keel-tape 1 1\nr 1000001 0 0 0 0 0\n"),
        std::string("keel-tape 1 -1\n"), std::string("keel-tape 1 1\nr 1 0 nan 0 0 0\n"),
        std::string("keel-tape 1 1\nc 1 0 0\n"), std::string("keel-tape 1 1\nunknown edit\n")}) {
    keel_tape::Tape keep; keep.seed = 99; std::istringstream wrong(bad);
    assert(!keel_tape::read(wrong, keep).empty() && keep.seed == 99);
  }
  const std::string malformed_start = "[{\"frame\":1,\"set\":\"x\"}]";
  std::istringstream invalid("keel-tape 1 1\nsource " + tape.source + "\nstart " + keel::sha256_hex(malformed_start) + " " + keel_tape::hex(malformed_start) + "\n");
  assert(!keel_tape::read(invalid, got).empty());
  std::cout << "play tape round trip and strict refusals pass\n";
}
