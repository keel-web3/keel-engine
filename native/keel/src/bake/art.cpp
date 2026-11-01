// keel/bake's instances, a unit's streams and frame, and the wall and ground atlases. wall-art.ts and ground-art.ts keep their
// draw order exactly: every picture here is one stream of rolls.
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>

#include "keel/bake_art.hpp"
#include "keel/colour.hpp"
#include "keel/dither.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/noise.hpp"

namespace keel {
namespace {

template <class T>
std::size_t z(T i) { return static_cast<std::size_t>(i); }
using Point = std::array<double, 2>;
double bayer(int x, int y) { return screen_at(ScreenId::bayer4, x, y); }
constexpr std::array<std::string_view, 11> IVY{".....3.....", "....343....", "...23432...", "3..23432..3", "23223432232", ".233444332.", "..2334332..", ".223343322.", "...23332...", "....232....", ".....1....."};

template <std::size_t N>
void pack(std::vector<float>& d, int o, const std::array<double, N>& a) {
  for (std::size_t i = 0; i < N; i += 1) d[z(o) + i] = static_cast<float>(a[i]);
}

}  // namespace

bool SpriteInstances::push(double x, double y, double zz, double u0, double v0, double w, double h, double ax, double ay, double layer, double flags, double scale) {
  if (count >= capacity) return false;
  pack<12>(data, count * instance_floats, {x, y, zz, u0, v0, w, h, ax, ay, layer, flags, scale});
  count += 1;
  return true;
}
bool LayerInstances::push(double x, double y, double zz, double u0, double v0, double w, double h, double ax, double ay, double layer, double look, double bias, double scale) {
  if (count >= capacity) return false;
  pack<14>(data, count * layer_instance_floats, {x, y, zz, u0, v0, w, h, ax, ay, layer, look, bias, scale, 0});
  count += 1;
  return true;
}

Stream layer_stream(std::string_view seed, std::uint32_t unit, std::string_view layer) {
  const int slot = layer == "body" ? 0 : layer == "wear" ? 1 : layer == "anim" ? 2 : -1;
  if (slot < 0) return stream(create_roll(derive_seed(seed, "population/unit/" + std::to_string(unit) + "/" + std::string(layer))), 0);
  const std::uint32_t block = unit / 65536;
  return stream(create_roll(derive_seed(seed, "population/units/" + std::to_string(block))), (unit % 65536) * 4 + static_cast<std::uint32_t>(slot));
}

int unit_frame(const ClipInfo& info, const PopAnim& anim, double dist, double time) {
  double u;
  if (info.cycle > 0) u = dist / (info.cycle * anim.stride);
  else {
    const double period = info.period * (anim.idle >= 0 && anim.idle < 4 ? idle_period[z(anim.idle)] : 1);
    u = time / period + anim.phase;
  }
  const double f = std::floor((u - std::floor(u)) * info.frames);
  return f >= info.frames ? info.frames - 1 : static_cast<int>(f);
}

std::vector<std::uint8_t> wall_art_pixels() {
  const int W = wall_art_width, H = wall_art_height;
  std::vector<std::uint8_t> data(z(W) * H * wall_art_layers * 2);
  const Roll roll = create_roll("6b65656c2d77616c6c2d6172742d763100");
  for (int tile = 0; tile < wall_art_layers; tile += 1) {
    SubStream R = roll.sub(700u + static_cast<std::uint32_t>(tile));
    const int base = tile * W * H * 2;
    const auto random = [&] { return R.next() / 65536.0; };
    const auto put = [&](double fx, double fy, double tone, bool plant = false) {
      const double rx = js_round(fx), ry = js_round(fy);
      if (rx < 0 || rx >= W || ry < 0 || ry >= H) return;
      const int x = static_cast<int>(rx), y = static_cast<int>(ry);
      // Dither is drawn in the material's own pixels, so it cannot crawl when the camera moves.
      const double q = std::floor(js::max(0.0, js::min(1.0, tone)) * 24 + bayer(x, y));
      const int i = base + (y * W + x) * 2;
      data[z(i)] = static_cast<std::uint8_t>(js_round(js::min(24.0, q) * 255 / 24));
      data[z(i) + 1] = plant ? 255 : 0;
    };
    const auto line = [&](const Point& a, const Point& b, double tone, bool plant = false, bool highlight = false) {
      const double dx = b[0] - a[0], dy = b[1] - a[1], n = js::max(1.0, std::ceil(js::max(std::fabs(dx), std::fabs(dy))));
      for (int i = 0; i <= n; i += 1) {
        const double x = a[0] + dx * i / n, y = a[1] + dy * i / n;
        if (highlight) put(x + 1, y, .69);
        put(x, y, tone, plant);
      }
    };
    // Broad pours and drainage first, small aggregate second.
    std::vector<double> field(17 * 9), grains(257);
    for (double& v : field) v = random();
    for (double& v : grains) v = random();
    const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
    for (int y = 0; y < H; y += 1) for (int x = 0; x < W; x += 1) {
      const int gx = x >> 4, gy = y >> 4;
      const double fx = (x & 15) / 16.0, fy = (y & 15) / 16.0;
      const double cloud = mix(mix(field[z(gy * 17 + gx)], field[z(gy * 17 + gx + 1)], fx), mix(field[z((gy + 1) * 17 + gx)], field[z((gy + 1) * 17 + gx + 1)], fx), fy) - .5;
      const double grain = grains[z((x * 67 + y * 139) % 257)];
      const double foot = js::max(0.0, (y - H * .7) / (H * .3));
      const double drain = grains[z((x / 3) % 257)];
      const double wear = tile == 0 ? .25 : .75;
      put(x, y, .61 + cloud * .16 + (grain - .5) * .065 - foot * wear * .13 - js::max(0.0, drain - .7) * wear * (static_cast<double>(y) / H) * .3);
    }
    // A real pour joint and recessed tie holes; only the weathered variant gets spreading stress cracks.
    for (int y = 0; y < H; y += 1) {
      put(127, y, .43);
      put(128, y, .67);
    }
    for (const int x : {25, 101, 153, 229}) for (const int y : {22, 91}) {
      put(x, y, .34);
      put(x + 1, y + 1, .69);
    }
    if (tile == 1 || tile == 3) {
      const auto fracture = [&](const std::vector<Point>& points, bool secondary = false) {
        for (std::size_t i = 1; i < points.size(); i += 1) line(points[i - 1], points[i], secondary ? .39 : .26, false, !secondary);
      };
      fracture({{184, 128}, {185, 114}, {179, 106}, {181, 97}, {171, 88}, {167, 78}, {150, 72}, {148, 59}, {137, 51}, {141, 38}, {129, 30}, {126, 15}, {113, 4}, {114, 0}});
      fracture({{167, 78}, {181, 74}, {185, 63}, {196, 55}, {195, 46}, {207, 38}, {213, 26}, {230, 20}, {236, 9}}, true);
      fracture({{150, 72}, {138, 76}, {124, 72}, {113, 80}, {105, 78}, {98, 87}, {87, 88}, {82, 98}}, true);
      fracture({{181, 97}, {201, 100}, {207, 112}, {220, 117}, {224, 128}}, true);
      fracture({{141, 38}, {152, 30}, {158, 28}, {167, 18}}, true);
    }
    if (tile < 2) continue;

    const auto leaf = [&](double cx, double cy, double angle, double size, double shade) {
      const double co = dcos(angle), si = dsin(angle);
      const int extent = static_cast<int>(std::ceil(size * 8));
      for (int y = -extent; y <= extent; y += 1) for (int x = -extent; x <= extent; x += 1) {
        const double u = js_round((x * co + y * si) / size + 5), v = js_round((-x * si + y * co) / size + 5);
        if (v < 0 || v >= 11 || u < 0 || u >= 11) continue;
        const char mark = IVY[z(v)][z(u)];
        if (mark == '.') continue;
        const double value = mark - '0';
        // A deep edge, a folded midtone, and tiny broken highlights.
        put(cx + x, cy + y, .13 + value * .069 + shade + (bayer(x, y) - .5) * .028, true);
      }
    };
    // The branch graph grows from explicit roots; every leaf is attached to a branch by a petiole.
    const std::vector<int> roots = tile == 2 ? std::vector<int>{23, 141, 235} : std::vector<int>{8, 42, 79, 169, 215, 250};
    const std::vector<int> reaches = tile == 2 ? std::vector<int>{60, 44, 76} : std::vector<int>{126, 96, 50, 57, 94, 124};
    struct LeafJob {
      double x, y, angle, size, shade;
    };
    std::vector<LeafJob> jobs;
    for (std::size_t root = 0; root < roots.size(); root += 1) {
      const int reach = reaches[root];
      Point p{static_cast<double>(roots[root]), H + 2.0};
      std::vector<Point> trunk{p};
      while (p[1] > H - reach) {
        const double px = p[0] + (random() - .5) * 10;
        const double py = p[1] - 7 - random() * 5;
        p = {px, py};
        trunk.push_back(p);
      }
      for (std::size_t i = 1; i < trunk.size(); i += 1) {
        const Point at = trunk[i];
        line(trunk[i - 1], at, .17, true);
        if (i < 3) line({trunk[i - 1][0] + 1, trunk[i - 1][1]}, {at[0] + 1, at[1]}, .27, true);
        for (const int side : {-1, 1}) {
          if (tile == 2 && random() < .2) continue;
          Point branch = at;
          const int length = 2 + static_cast<int>(std::floor(random() * (tile == 2 ? 2 : 4)));
          for (int j = 0; j < length; j += 1) {
            const double nx = branch[0] + side * (3 + random() * 4);
            const double ny = branch[1] - 2 - random() * 4;
            const Point next{nx, ny};
            line(branch, next, .19, true);
            branch = next;
            for (const int face : {-1, 1}) {
              const double x = branch[0] + face * (2 + random() * 2);
              const double y = branch[1] - 2 + random() * 3;
              line(branch, {x, y}, .22, true);
              const double angle = face * (.45 + random() * 1.3);
              const double size = .5 + random() * .3;
              const double shade = (random() - .5) * .09;
              jobs.push_back({x, y, angle, size, shade});
            }
          }
        }
      }
    }
    // Back-to-front leaf layering gives each clump dark recesses and a readable lit edge.
    std::stable_sort(jobs.begin(), jobs.end(), [](const LeafJob& a, const LeafJob& b) { return a.shade < b.shade; });
    for (const LeafJob& l : jobs) leaf(l.x, l.y, l.angle, l.size, l.shade);
  }
  return data;
}

std::vector<std::uint8_t> ground_art_pixels() {
  using Mask = std::vector<std::string_view>;
  static const Mask TUFT{"...3......3..", ".3.43...34...", "..343.3.43.3.", "...34343433..", ".233434332...", "..2233322....", "....111......"};
  static const Mask STONE{"..333..", ".34432.", "3443322", ".33221.", "..111.."};
  static const Mask LEAF{"..3..", ".343.", "2332.", ".21.."};
  const int S = ground_art_size;
  std::vector<std::uint8_t> data(z(S) * S * ground_art_layers * 2);
  const Roll roll = create_roll("6b65656c2d67726f756e642d6172742d31");
  const auto wrap = [&](double n) { return static_cast<int>(static_cast<std::int64_t>(js_round(n))) & (S - 1); };
  for (int layer = 0; layer < ground_art_layers; layer += 1) {
    const int base = layer * S * S * 2;
    SubStream R = roll.sub(900u + static_cast<std::uint32_t>(layer));
    const auto random = [&] { return R.next() / 65536.0; };
    const auto put = [&](double fx, double fy, double tone, bool grass) {
      const int x = wrap(fx), y = wrap(fy), i = base + (y * S + x) * 2;
      data[z(i)] = static_cast<std::uint8_t>(js_round(js::min(24.0, js::max(0.0, std::floor(tone * 24 + bayer(x, y)))) * 255 / 24));
      data[z(i) + 1] = grass ? 255 : 0;
    };
    const auto line = [&](double x, double y, double dx, double dy, double tone) {
      const double n = js::max(1.0, std::ceil(js::max(std::fabs(dx), std::fabs(dy))));
      for (int i = 0; i <= n; i += 1) put(x + dx * i / n, y + dy * i / n, tone, false);
    };
    // Periodic low-contrast substrate: drawn features supply the structure.
    for (int y = 0; y < S; y += 1) for (int x = 0; x < S; x += 1) {
      const double cell = hash2(x >> 3, y >> 3, layer + 17), grain = hash2(x, y, layer + 61);
      put(x, y, (layer < 2 ? .49 : .44) + (cell - .5) * .065 + (grain - .5) * .07, layer < 2);
    }
    const auto stamp = [&](const Mask& mask, double x, double y, int scale, bool grass, double shade) {
      const int turn = static_cast<int>(std::floor(random() * 4));
      const int flip = random() < .5 ? -1 : 1;
      for (int v = 0; v < static_cast<int>(mask.size()); v += 1) for (int u = 0; u < static_cast<int>(mask[z(v)].size()); u += 1) {
        const char mark = mask[z(v)][z(u)];
        if (mark == '.') continue;
        for (int a = 0; a < scale; a += 1) for (int b = 0; b < scale; b += 1) {
          const int px = (u * scale + a) * flip, py = v * scale + b;
          put(x + (turn == 0 ? px : turn == 1 ? -py : turn == 2 ? -px : py), y + (turn == 0 ? py : turn == 1 ? px : turn == 2 ? -py : -px), .15 + (mark - '0') * .12 + shade, grass);
        }
      }
    };
    // Short, angular scars with chipped shoulders. Wrapping keeps complete features at tile boundaries.
    if (layer == 1) for (int patch = 0; patch < 38; patch += 1) {
      double x = random() * S;
      double y = random() * S;
      const int dx = random() < .5 ? -1 : 1;
      const int dy = random() < .5 ? -1 : 1;
      const int length = 8 + static_cast<int>(std::floor(random() * 23));
      for (int j = 0; j < length; j += 1) {
        const int width = 2 + static_cast<int>(std::floor(random() * 5));
        const double envelope = js::min(1.0, js::min(j / 4.0, (length - j) / 4.0));
        for (int v = -width; v <= width; v += 1) if (std::abs(v) <= width * envelope) {
          put(x, y + v, .34 + random() * .13, false);
          if (v == -width) put(x, y + v - 1, .63, true);
        }
        x += dx;
        y += random() < .45 ? dy : 0;
      }
    }
    // Clods and pebbles have faces and contact shadows.
    const int stones = layer == 3 ? 1150 : layer == 2 ? 310 : layer == 1 ? 45 : 8;
    for (int i = 0; i < stones; i += 1) {
      const double x = random() * S;
      const double y = random() * S;
      const int scale = layer == 3 && random() < .12 ? 2 : 1;
      const double shade = (random() - .5) * .16 - (layer == 2 ? .1 : 0);
      stamp(STONE, x, y, scale, false, shade);
    }
    if (layer < 3) {
      // Families of neighbouring fans make clumps.
      const int clusters = layer == 0 ? 310 : layer == 1 ? 210 : 110;
      for (int i = 0; i < clusters; i += 1) {
        const double x = random() * S;
        const double y = random() * S;
        const double shade = (random() - .5) * .13;
        for (int j = 0; j < (layer == 1 ? 4 : 2); j += 1) {
          const double tx = x + random() * 12;
          const double ty = y + random() * 12;
          stamp(TUFT, tx, ty, layer == 1 && j == 0 ? 2 : 1, true, shade);
        }
      }
    }
    if (layer == 1 || layer == 2) for (int i = 0; i < 32; i += 1) {
      const double x = random() * S;
      const double y = random() * S;
      if (i % 3 == 0) {
        const double dx = 4 + random() * 6;
        const double dy = 2 + random() * 5;
        line(x, y, dx, dy, .25);
        line(x + 2, y, 4, 2, .57);
      } else stamp(LEAF, x, y, 1, false, -.03);
    }
  }
  return data;
}

}  // namespace keel
