// What early3d_game.mol's cut draws when it runs with no console behind it: nothing, so a replay compares its state only.
#pragma once

namespace stubs {
namespace draw {
template <class T> Art model(const T&, int16_t, int16_t, int16_t, uint8_t) { return {}; }
inline Art point(int16_t, int16_t, int16_t, uint8_t) { return {}; }
}
namespace show {
inline Art follow(int16_t, int16_t, int16_t, uint8_t) { return {}; }
inline Art meter(uint8_t, int16_t, int16_t) { return {}; }
}
}
