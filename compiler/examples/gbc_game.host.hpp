// What gbc_game.mol's cut draws when it runs with no cartridge behind it: nothing, so a replay compares its state only.
#pragma once

namespace stubs {
namespace draw {
template <class T> Art sheet(const T&, int16_t, int16_t, uint8_t) { return {}; }
inline Art spot(int16_t, int16_t, uint8_t) { return {}; }
}
namespace show {
inline Art camera(int16_t, int16_t) { return {}; }
inline Art meter(uint8_t, int16_t, int16_t) { return {}; }
}
}
