// The editor's saved states: inside the editor a play build holds a copy of the game every K ticks, so `g T` puts back the
// nearest one at or before T and steps on from there, rather than playing the tape from tick 0. MOLTEN.md, "Saved states
// (M13)". [private]
//   K starts at 300 ticks, five seconds of play. A jump then steps at most 299 ticks: ship.mol's six ships take 0.6 ms on
//   yuna-mbp, where playing from tick 0 took 91 ms on average over a 10-minute tape.
//   The cap is 256 MB unless KEEL_EDITOR_STATES_MB says otherwise, fractions and all (0 holds none). ship.mol holds 47 KB a
//   state, 5.6 MB for 10 minutes, so the cap is room for worlds 45 times that. Past it, K doubles and every state off the new
//   K goes: a long tape stays covered end to end, and only the steps per jump grow.
// Whatever the tape no longer plays to goes: the ticks after a cut, and every state after a tuning or another tape.
// No SDL here, so the suite's stand-in host holds states with this same code.
#pragma once
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <map>
#include <memory>
#include <utility>

#if defined(__APPLE__)
#include <malloc/malloc.h>
#elif defined(__GLIBC__)
#include <malloc.h>
#endif

namespace keel_editor {

/** Bytes the heap holds now, so a state's cost is what holding it took. 0 where the heap can't say. */
inline std::size_t heap_bytes() {
#if defined(__APPLE__)
  malloc_statistics_t s{};
  malloc_zone_statistics(nullptr, &s);
  return s.size_in_use;
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
  return mallinfo2().uordblks;
#else
  return 0;
#endif
}

template <class Held>
class States {
 public:
  static constexpr long long kEvery = 300;
  static constexpr std::size_t kCapMb = 256;

  States() {
    const char* mb = std::getenv("KEEL_EDITOR_STATES_MB");
    cap_ = std::size_t((mb != nullptr && *mb != 0 ? std::strtod(mb, nullptr) : double(kCapMb)) * double(1 << 20));
  }

  /** Ticks between held states, now. */
  long long every() const { return every_; }
  std::size_t count() const { return held_.size(); }
  /** What the held states took, in bytes. */
  std::size_t bytes() const { return bytes_; }

  /** True when a state at this tick is wanted and not held yet. */
  bool due(long long tick) const { return cap_ != 0 && !too_big_ && tick % every_ == 0 && held_.count(tick) == 0; }

  /** Holds what `take` makes for this tick, and what it took. Past the cap, K doubles until it fits; a state that
      doesn't fit alone isn't held. */
  template <class Take>
  void hold(long long tick, Take&& take) {
    const std::size_t before = heap_bytes();
    std::unique_ptr<Held> got = take();
    if (got == nullptr) return;
    const std::size_t after = heap_bytes();
    const std::size_t cost = after > before ? after - before : sizeof(Held);
    bytes_ += cost;
    held_.emplace(tick, Slot{std::move(got), cost});
    while (bytes_ > cap_ && !held_.empty()) {
      if (held_.size() == 1) {
        held_.clear(), bytes_ = 0, too_big_ = true;  // Until the next tuning or tape.
        return;
      }
      every_ *= 2;
      for (auto it = held_.begin(); it != held_.end();) {
        if (it->first % every_ == 0) {
          ++it;
          continue;
        }
        bytes_ -= it->second.cost;
        it = held_.erase(it);
      }
    }
  }

  /** The state held nearest at or before `tick`, and its tick; null if none. */
  const Held* nearest(long long tick, long long& at) const {
    auto it = held_.upper_bound(tick);
    if (it == held_.begin()) return nullptr;
    --it;
    at = it->first;
    return it->second.held.get();
  }

  /** Lets go of every state after `tick`: the tape plays something else from there. */
  void drop_after(long long tick) {
    for (auto it = held_.upper_bound(tick); it != held_.end();) {
      bytes_ -= it->second.cost;
      it = held_.erase(it);
    }
  }

  /** Lets go of all of them, and K is 300 again: a tuning, or another tape. */
  void clear() {
    held_.clear();
    bytes_ = 0;
    every_ = kEvery;
    too_big_ = false;
  }

 private:
  struct Slot {
    std::unique_ptr<Held> held;
    std::size_t cost = 0;
  };
  std::map<long long, Slot> held_;
  std::size_t bytes_ = 0, cap_ = 0;
  long long every_ = kEvery;
  bool too_big_ = false;
};

}  // namespace keel_editor
