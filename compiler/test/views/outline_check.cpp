#include "editor_scene.hpp"
#include <cassert>

int main() {
  keel_editor::OutlineWork work;
  keel_editor::OutlinePace pace;
  pace.drawn(keel_editor::OutlinePace::whole, "old", "ship 8x8", 0, true);
  assert(pace.due("moving", "ship 8x8", 251) == keel_editor::OutlinePace::quick);
  work.alone.assign(8 * 8 * 4, 0);
  work.alone[(3 * 8 + 3) * 4] = 255;
  work.begin("moving", "ship 8x8", "scene-a", 251);
  assert(work.pending() && pace.has && pace.key == "old"); // Frame N keeps the old ring.
  assert(work.valid("moving-again", "scene-a")); // Camera/tick motion is expected.
  std::vector<std::uint8_t> bare(8 * 8 * 4), mask, none;
  int box[4];
  assert(keel_editor::mask_alone(none, none, work.alone, bare, 8, 8, mask, box));
  assert(!keel_editor::ring_of(mask, 8, 8, box).full.empty());
  pace.drawn(keel_editor::OutlinePace::quick, work.key, work.ident, work.at, true);
  work.cancel();
  assert(!work.pending() && pace.key == "moving" && pace.has); // Frame N+1 replaces it.
  for (const char* stale : {"selection-b", "scene-b", "viewport-b"}) {
    work.alone.assign(4, 1);
    work.begin("moving", "ship 8x8", "scene-a", 500);
    assert(!work.valid("next", stale) && !work.pending() && work.alone.empty());
    assert(pace.key == "moving" && pace.has);
  }
  work.begin("moving", "ship 8x8", "scene-a", 500);
  assert(!work.valid("", "scene-a"));
}
