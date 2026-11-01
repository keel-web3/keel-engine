// street/roadside.ts: the roadside's infrastructure, piece by piece, each in its own frame.
#include <algorithm>
#include <array>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

namespace keel::arch {

HookedPiece pylon(Placer& p, double H) {
  const double b0 = H * 0.1, yW = H * 0.62, b1 = 1.05, yT = H - 2, b2 = 0.5;
  const auto hw = [&](double y) { return y <= yW ? b0 + ((b1 - b0) * (y + 0.6)) / (yW + 0.6) : b1 + ((b2 - b1) * (y - yW)) / (yT - yW); };
  for (double sx : {-1.0, 1.0}) {
    for (double sz : {-1.0, 1.0}) {
      add_capsule(p, 2, {sx * (b0 + 0.06), -0.6, sz * (b0 + 0.06)}, {sx * b1, yW, sz * b1}, 0.2, S::pole);
      add_capsule(p, 2, {sx * b1, yW, sz * b1}, {sx * b2, yT, sz * b2}, 0.15, S::pole);
    }
  }
  const std::array<double, 4> levels{0.4, yW / 2, yW, yT};
  for (int k = 0; k + 1 < 4; k += 1) {
    const double y0 = levels[static_cast<std::size_t>(k)], y1 = levels[static_cast<std::size_t>(k + 1)], h0 = hw(y0), h1 = hw(y1), z = k % 2 ? 1 : -1;
    for (double f : {-1.0, 1.0}) {
      add_capsule(p, 1, {f * h0, y0, -z * h0}, {f * h1, y1, z * h1}, 0.07, S::pole);
      add_capsule(p, 1, {-z * h0, y0, f * h0}, {z * h1, y1, f * h1}, 0.07, S::pole);
    }
  }
  for (double f : {-1.0, 1.0}) {
    add_box(p, 1, 0, yW, f * b1, b1, 0.07, 0.07, S::pole);
    add_box(p, 1, f * b1, yW, 0, 0.07, 0.07, b1, S::pole);
  }
  std::vector<Hook> hooks;
  const std::array<std::array<double, 2>, 2> arms{{{yW + 0.8, H * 0.23}, {H * 0.83, H * 0.16}}};
  for (const auto& arm : arms) {
    const double y = arm[0], L = arm[1];
    add_box(p, 2, 0, y, 0, L, 0.28, 0.55, S::pole);
    for (double f : {-1.0, 1.0}) {
      add_capsule(p, 1, {f * hw(y + 2.6), y + 2.6, 0}, {f * (L - 0.3), y + 0.2, 0}, 0.07, S::pole);
      add_box(p, 1, f * (L - 0.3), y - 1.35, 0, 0.13, 1.05, 0.13, S::shelterGlass);
      hooks.push_back({f * (L - 0.3), y - 2.45, 0});
    }
  }
  add_box(p, 2, 0, yT + 1, 0, 0.45, 1, 0.45, S::pole);
  add_box(p, 1, 0, yT + 1.8, 0, 1.6, 0.12, 0.25, S::pole);
  return {b0 + 0.25, std::move(hooks)};
}

HookedPiece steel_pole(Placer& p, double H) {
  add_box(p, 2, 0, H * 0.3, 0, 0.36, H * 0.3, 0.36, S::pole);
  add_box(p, 2, 0, H * 0.8, 0, 0.26, H * 0.2, 0.26, S::pole);
  std::vector<Hook> hooks;
  const std::array<std::array<double, 2>, 3> arms{{{H - 1, 2.4}, {H - 3.6, 1.5}, {H - 6.2, 2.4}}};
  for (const auto& arm : arms) {
    const double y = arm[0], x = arm[1];
    add_box(p, 1, x / 2 + 0.1, y, 0, x / 2 + 0.1, 0.12, 0.12, S::pole);
    add_box(p, 1, x, y - 0.8, 0, 0.1, 0.7, 0.1, S::shelterGlass);
    hooks.push_back({x, y - 1.5, 0});
  }
  return {0.45, std::move(hooks)};
}

HookedPiece utility_pole(Placer& p, double H, bool can) {
  add_box(p, 1, 0, H / 2 - 0.3, 0, 0.13, H / 2 + 0.3, 0.13, S::wood);
  add_box(p, 1, 0, H - 0.55, 0.2, 0.07, 0.07, 1.1, S::wood);
  std::vector<Hook> hooks;
  for (double z : {-0.75, 0.35, 1.2}) {
    add_box(p, 0, 0, H - 0.38, z, 0.06, 0.1, 0.06, S::shelterGlass);
    hooks.push_back({0, H - 0.3, z});
  }
  if (can) {
    add_box(p, 0, 0, H - 2.3, -0.42, 0.3, 0.48, 0.3, S::frame);
    add_box(p, 0, 0, H - 1.75, -0.42, 0.33, 0.05, 0.33, S::housing);
  }
  return {0.2, std::move(hooks)};
}

void wire(Placer& p, int lod, const Hook& a, const Hook& b, double sag, int segs, double r, AnySlot slot) {
  Hook prev = a;
  for (int k = 1; k <= segs; k += 1) {
    const double t = static_cast<double>(k) / segs, drop = 4 * sag * t * (1 - t);
    const Hook q{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t - drop, a[2] + (b[2] - a[2]) * t};
    add_capsule(p, lod, prev, q, r, slot);
    prev = q;
  }
}

std::vector<GantryBoard> gantry(Placer& p, double reach, double half) {
  for (double f : {-1.0, 1.0}) {
    add_box(p, 1, f * reach, 3.95, 0.4, 0.22, 3.95, 0.22, S::frame);
    add_box(p, 0, f * reach, 0.25, 0.4, 0.5, 0.25, 0.6, S::plinth);
  }
  for (double y : {6.55, 7.85}) {
    for (double z : {0.0, 0.8}) add_box(p, 1, 0, y, z, reach + 0.2, 0.07, 0.07, S::frame);
  }
  const double n = js::max(4, js_round((2 * reach) / 2.4));
  for (double k = 0; k < n; k += 1) {
    const bool odd = std::fmod(k, 2) != 0;
    const double x0 = -reach + (2 * reach * k) / n, x1 = -reach + (2 * reach * (k + 1)) / n, lo = odd ? 7.85 : 6.55, hi = odd ? 6.55 : 7.85;
    for (double z : {0.0, 0.8}) add_capsule(p, 0, {x0, lo, z}, {x1, hi, z}, 0.04, S::frame);
  }
  const double w = js::min(3.6, half * 0.47);
  std::vector<GantryBoard> boards;
  for (double f : {-1.0, 1.0}) {
    const double x = f * (half / 2), z = f > 0 ? -0.2 : 1.0, face = f > 0 ? -1 : 1;
    add_box(p, 1, x, 7.2, z, w, 0.8, 0.06, S::binGreen);
    add_box(p, 0, x, 7.2, z + face * 0.07, w - 0.12, 0.72, 0.01, S::frame);
    add_box(p, 0, x, 7.2, z + face * 0.08, w - 0.2, 0.64, 0.01, S::binGreen);
    for (const auto& line : std::array<std::array<double, 2>, 2>{{{0.22, 0.75}, {-0.18, 0.5}}}) add_box(p, 0, x - w * (1 - line[1]) * 0.6, 7.2 + line[0], z + face * 0.1, w * line[1] * 0.8, 0.09, 0.01, S::adPanel);
    add_box(p, 1, x + w - 0.8, 8.25, z, 0.7, 0.25, 0.05, S::binGreen);
    boards.push_back({x, 7.2, z + face * 0.11, 2 * w, 1.6, static_cast<int>(face)});
  }
  return boards;
}

void rail_run(Placer& p, double len) {
  add_box(p, 1, 0, 0.62, 0, 0.08, 0.17, len / 2, S::frame);
  for (double z : {-len / 2 + 0.1, len / 2 - 0.1}) add_box(p, 0, -0.14, 0.4, z, 0.07, 0.4, 0.07, S::pole);
}

void wall_panel(Placer& p, double len, double h) {
  const double key = js_round(p.frame.x * 31 + p.frame.z * 17);
  const double u = 8 + std::floor(p.D.u("wallSurfaceU", key) * 900), v = std::floor(p.D.u("wallSurfaceV", key) * 900);
  add_box(p, 2, 0, h / 2 - 0.3, 0, 0.14, h / 2 + 0.3, len / 2, S::plinth, {.metric = std::array<double, 4>{len, h + 0.6, u, v}});
  add_box(p, 1, 0.1, h / 2, -len / 2 + 0.1, 0.18, h / 2 + 0.1, 0.12, S::frame);
  add_box(p, 0, 0, h + 0.05, 0, 0.2, 0.06, len / 2, S::paving);
}

double billboard(Placer& p, const std::string& id, double pole, double w, double h) {
  add_box(p, 2, 0, pole / 2, -1.2, 0.4, pole / 2, 0.4, S::pole);
  const double turn = 0.32, y = pole + h / 2 + 0.3;
  add_box(p, 1, 0, pole + 0.15, -1.2, 0.5, 0.15, 0.5, S::frame);
  for (double f : {-1.0, 1.0}) {
    const double cx = f * (w / 2) * dcos(turn), cz = -(w / 2) * dsin(turn);
    Placer face = sub_placer(p, cx, cz, -f * turn);
    add_box(face, 2, 0, y, 0, w / 2, h / 2, 0.12, S::adPanel);
    add_box(face, 1, 0, y, -0.18, w / 2 + 0.1, h / 2 + 0.1, 0.06, S::frame);
    add_box(face, 0, 0, pole + 0.22, 0.4, w / 2, 0.04, 0.4, S::frame);
    add_ad(face, id + ":" + (f < 0 ? "a" : "b"), AdKind::billboard, 0, y, 0.14, w, h);
  }
  return 0.45;
}

double radio_mast(Placer& p, double H) {
  const double r0 = 2.4, r1 = 0.55;
  const auto at = [](double k, double r, double y) -> Hook { return {r * dsin((k * 2 * kPi) / 3), y, r * dcos((k * 2 * kPi) / 3)}; };
  const auto rad = [&](double y) { return r0 + ((r1 - r0) * y) / H; };
  for (double k = 0; k < 3; k += 1) add_capsule(p, 2, at(k, r0, -0.5), at(k, r1, H), 0.16, S::pole);
  const double n = 6;
  for (double i = 0; i < n; i += 1) {
    const double y0 = (H * i) / n, y1 = (H * (i + 1)) / n;
    for (double k = 0; k < 3; k += 1) add_capsule(p, 1, at(k, rad(y0), y0), at(std::fmod(k + 1, 3), rad(y1), y1), 0.06, S::pole);
  }
  add_box(p, 1, 0, H * 0.72, 0, rad(H * 0.72) + 0.5, 0.08, rad(H * 0.72) + 0.5, S::frame);
  for (double k = 0; k < 3; k += 1) {
    const Hook q = at(k, rad(H * 0.8) + 0.35, 0);
    add_box(p, 1, q[0], H * 0.8, q[2], 0.3, 1.2, 0.3, S::frame, {.turn = (k * 2 * kPi) / 3});
  }
  add_box(p, 0, 0, H * 0.62, rad(H * 0.62) + 0.4, 0.7, 0.7, 0.15, S::sculpture);
  add_box(p, 2, 0, H + 1.6, 0, 0.12, 1.6, 0.12, S::pole);
  add_box(p, 2, 0, H + 3.3, 0, 0.3, 0.25, 0.3, S::signalRed);
  add_box(p, 1, 0, H * 0.5, 0, rad(H * 0.5) + 0.2, 0.2, 0.2, S::signalRed);
  return r0 + 0.25;
}

double sign_variant(double v) { return std::fmod(std::fabs(std::trunc(std::isfinite(v) ? v : 0)), 24); }

namespace {

std::string_view glyph(char ch) {
  switch (ch) {
    case '0': return "111101101101111";
    case '1': return "010110010010111";
    case '2': return "111001111100111";
    case '3': return "111001111001111";
    case '4': return "101101111001001";
    case '5': return "111100111001111";
    case '6': return "111100111101111";
    case '7': return "111001010010010";
    case '8': return "111101111101111";
    case '9': return "111101111001111";
    case 'S': return "111100111001111";
    case 'T': return "111010010010010";
    case 'O': return "111101101101111";
    case 'P': return "110101110100100";
    default: return {};
  }
}
using K = TrafficSignKind;
enum class Shape { rect, circle, octagon, triangle, diamond };

}  // namespace

double traffic_sign(Placer& p, TrafficSignKind kind, double limit, const TrafficSignOptions& options) {
  const double variant = sign_variant(options.variant ? *options.variant : std::floor(p.D.u("signVariant", p.frame.x, p.frame.z) * 24));
  const double scale = .86 + std::fmod(variant, 4) * .075, y = 2.15 + std::fmod(std::floor(variant / 4), 3) * .19;
  const double direction = options.direction ? *options.direction : (std::fmod(variant, 2) != 0 ? -1 : 1);
  const bool twin = traffic_sign_radius(kind, variant) > .2;
  const AnySlot post = variant >= 16 ? S::wood : variant >= 8 ? S::frame : S::pole;
  const auto foot = [&](double x) {
    add_box(p, 1, x, y / 2, 0, std::fmod(variant, 3) == 0 ? .055 : .04, y / 2 + .25, .045, post);
    add_box(p, 0, x, .055, 0, .1, .055, .1, S::frame);
  };
  if (twin) {
    foot(-.33);
    foot(.33);
  } else foot(0);
  for (double dy : {-.26, .26}) add_box(p, 0, 0, y + dy * scale, .025, twin ? .43 : .15, .035, .06, S::frame);
  const bool odd = std::fmod(variant, 2) == 1;
  const Shape shape = kind == K::stop ? Shape::octagon : kind == K::yield ? Shape::triangle : kind == K::no_entry || kind == K::no_parking || (kind == K::speed && odd) ? Shape::circle : kind == K::crossing || kind == K::bend || kind == K::merge ? Shape::diamond : Shape::rect;
  const bool warning = kind == K::crossing || kind == K::bend || kind == K::merge || kind == K::chevron;
  const bool blue = kind == K::one_way || kind == K::parking;
  const bool red = kind == K::stop || kind == K::yield || kind == K::no_entry || kind == K::no_parking || (kind == K::speed && shape == Shape::circle);
  const double hw = (kind == K::one_way || kind == K::chevron ? .77 : .55) * scale, hh = (kind == K::one_way || kind == K::chevron ? .36 : .56) * scale;
  const auto plate = [&](double size, double z, double depth, AnySlot slot) {
    if (shape == Shape::rect) {
      add_box(p, 1, 0, y, z, hw * size, hh * size, depth, slot);
      return;
    }
    const double bands = 12;
    for (double k = 0; k < bands; k++) {
      const double a = -1 + k * 2 / bands, b = a + 2 / bands, t = js::min(std::fabs(a), std::fabs(b));
      const double width = shape == Shape::circle ? std::sqrt(js::max(0, 1 - t * t)) : shape == Shape::octagon ? js::min(1, 1.41421356237 - t) : shape == Shape::diamond ? 1 - t : (b + 1) / 2;
      add_box(p, 1, 0, y + (a + b) / 2 * hh * size, z, js::max(.03, width) * hw * size, hh * size / bands, depth, slot);
    }
  };
  plate(1, .07, .033, red ? S::signalRed : S::housing);
  plate(.87, .112, .012, kind == K::stop || kind == K::no_entry ? S::signalRed : blue ? S::signBlue : warning ? S::bollard : S::adPanel);
  const AnySlot ink = kind == K::stop || kind == K::no_entry || blue ? S::adPanel : S::housing;
  const auto mark_in = [&](double x, double dy, double w, double h, AnySlot slot) { add_box(p, 1, -x * scale, y + dy * scale, .137, w * scale, h * scale, .008, slot); };
  const auto mark = [&](double x, double dy, double w, double h) { mark_in(x, dy, w, h, ink); };
  const auto letters = [&](const std::string& word) {
    const double len = static_cast<double>(word.size());
    const double cell = js::min(.115, .82 / (len * 4 - 1)), start = -(len * 4 - 2) * cell / 2;
    for (std::size_t i = 0; i < word.size(); ++i) {
      const std::string_view bits = glyph(word[i]);
      if (bits.empty()) continue;
      for (int n = 0; n < 15; n++) {
        if (bits[static_cast<std::size_t>(n)] == '1') mark(start + (static_cast<double>(i) * 4 + n % 3) * cell, (2 - n / 3) * cell, cell * .46, cell * .46);
      }
    }
  };
  if (kind == K::speed) letters(num(js::max(10, js::min(130, js_round(limit / 10) * 10))));
  else if (kind == K::stop) letters("STOP");
  else if (kind == K::no_entry) mark(0, 0, .37, .075);
  else if (kind == K::parking || kind == K::no_parking) {
    letters("P");
    if (kind == K::no_parking) {
      for (int k = 0; k < 12; k++) mark_in(-.31 + k * .056, -.31 + k * .056, .035, .035, S::signalRed);
    }
  } else if (kind == K::yield) {
    if (std::fmod(variant, 3) == 0) {
      mark(0, .11, .025, .12);
      mark(0, -.07, .025, .025);
    }
  } else if (kind == K::merge) {
    mark(direction * .08, 0, .035, .3);
    for (int k = 0; k < 6; k++) mark(direction * (-.2 + k * .05), -.18 + k * .05, .035, .04);
    for (int k = 0; k < 3; k++) mark(direction * .08, .23 + k * .04, .11 - k * .035, .025);
  } else if (kind == K::chevron) {
    for (double x : {-.24, .14}) {
      for (int k = 0; k < 6; k++) {
        mark(direction * (x + k * .045), -.21 + k * .042, .035, .035);
        mark(direction * (x + k * .045), .21 - k * .042, .035, .035);
      }
    }
  } else if (kind == K::one_way || kind == K::bend) {
    mark(direction * -.11, 0, .23, .045);
    if (kind == K::bend) mark(direction * -.3, -.1, .045, .13);
    for (int k = 0; k < 5; k++) mark(direction * (.1 + k * .045), 0, .028, .2 - k * .036);
  } else {
    mark(0, .22, .055, .055);
    mark(0, .055, .035, .1);
    for (int k = 0; k < 4; k++) {
      mark(-.045 * k, -.055 - k * .052, .028, .032);
      mark(.045 * k, -.055 - k * .052, .028, .032);
    }
    mark(-.1, .045, .1, .025);
    mark(.1, 0, .1, .025);
    for (int k = -1; k <= 1; k++) mark(k * .14, -.31, .045, .02);
  }
  for (double dy : {-.36, .36}) {
    if (shape != Shape::triangle && shape != Shape::diamond && hh > .42) add_box(p, 0, 0, y + dy * scale, .152, .017, .017, .012, S::frame);
  }
  if (std::fmod(variant, 3) == 1 && kind != K::stop && kind != K::yield) {
    add_box(p, 1, 0, y - hh - .2, .08, .28 * scale, .11, .025, S::adPanel);
    add_box(p, 1, 0, y - hh - .2, .11, .18 * scale, .023, .01, S::housing);
    for (int k = 0; k < 3; k++) add_box(p, 1, -direction * (.12 + k * .035) * scale, y - hh - .2, .112, .023, .075 - k * .023, .009, S::housing);
  }
  return traffic_sign_radius(kind, variant);
}

double traffic_camera(Placer& p) {
  add_box(p, 1, 0, 3.2, 0, 0.1, 3.2, 0.1, S::pole);
  add_box(p, 1, 0.75, 6.3, 0, 0.75, 0.06, 0.06, S::pole);
  add_box(p, 0, 1.4, 6.05, 0.15, 0.17, 0.17, 0.42, S::housing);
  add_box(p, 0, 1.4, 6.05, 0.58, 0.1, 0.1, 0.02, S::lampCool);
  add_box(p, 0, 0, 1.2, -0.15, 0.25, 0.35, 0.12, S::frame);
  return 0.15;
}

}  // namespace keel::arch

namespace keel {

double traffic_sign_radius(TrafficSignKind kind, double variant) {
  return (kind == TrafficSignKind::one_way || kind == TrafficSignKind::parking) && std::fmod(arch::sign_variant(variant), 4) == 3 ? .44 : .12;
}

std::vector<BuildingSolid> traffic_sign_solids(TrafficSignKind kind, double limit, double x, double y, double z, double yaw, const TrafficSignOptions& options) {
  std::vector<BuildingSolid> solids;
  std::vector<PlantSpot> plants;
  std::vector<AdSlotSpec> ads;
  const Draws D("traffic", std::string(name_of(kind)) + ":" + arch::num(x) + ":" + arch::num(z));
  arch::Placer p = arch::placer_at(D, x, z, yaw, solids, plants, ads, y);
  arch::traffic_sign(p, kind, limit, options);
  return solids;
}

}  // namespace keel
