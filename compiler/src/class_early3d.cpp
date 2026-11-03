// The early 3D class: the cut as C, a recipe's mesh levels and eight-view sheets, a builder, and what that cost.
// A level is the recipe's real triangles, merged on a grid until they fit `fix ... mesh: N`. A sheet is those same
// triangles seen from eight sides. Triangles are flat, with light baked in, so every console draws the same colours.
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "check.hpp"
#include "early3d.hpp"
#include "format.hpp"
#include "lower_c.hpp"
#include "machine_art.hpp"
#include "target.hpp"
#include "tools.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const int kStride = 8;  // Floats a vertex in a recipe's art.

struct Tri {
  std::array<double, 9> p;
  std::array<uint8_t, 3> rgb;
  int paint = 0;
  std::array<double, 3> base{};  // The part's own colour, 0..1, before light.
};

struct Level {
  std::vector<Tri> tris;
  // With a target's `art.texture` rules: a place on the sheet's page and a light a vertex, as these machines drew.
  std::vector<std::array<uint8_t, 6>> uv;
  std::vector<std::array<uint8_t, 9>> shade;
  int page = -1;
};

// One mesh texture page: 4-bit indices, packed, and sixteen machine colours.
struct Page {
  std::vector<uint8_t> pixels;
  std::array<uint16_t, 16> palette{};
};

struct Baked {
  std::string name;
  int views = 8, size = 32;
  double reach = 1;
  int near = -1, far = -1;       // Mesh numbers, or -1.
  std::vector<uint8_t> pixels;   // Packed, view after view.
  std::array<uint16_t, 16> palette{};
};

std::array<double, 3> cross(const double* a, const double* b, const double* c) {
  double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
  std::array<double, 3> n{uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
  double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  if (size == 0) return {0, 1, 0};
  return {n[0] / size, n[1] / size, n[2] / size};
}

// A fixed sun, up and to one side, in the body's axes: the light is baked, as a machine with no lighting would.
std::array<uint8_t, 3> lit(const std::array<double, 3>& colour, const std::array<double, 3>& normal) {
  const double sx = 0.40, sy = 0.82, sz = 0.41;
  double d = std::abs(normal[0] * sx + normal[1] * sy + normal[2] * sz);
  double light = 0.42 + 0.58 * d;
  auto level = [&](double v) { return uint8_t(std::clamp(int(v * light * 255.0 + 0.5), 8, 255)); };
  return {level(colour[0]), level(colour[1]), level(colour[2])};
}

std::vector<Tri> read_art(const std::vector<float>& art, const std::vector<double>& colours) {
  std::vector<Tri> out;
  size_t count = art.size() / kStride;
  for (size_t i = 0; i + 2 < count; i += 3) {
    Tri t;
    for (size_t k = 0; k < 3; k += 1) {
      for (size_t j = 0; j < 3; j += 1) t.p[k * 3 + j] = art[(i + k) * kStride + j];
    }
    int code = int(art[i * kStride + 7]);
    t.paint = code;
    size_t which = code == 0 ? 0 : code == 1 || code == 4 ? 1 : 2;
    std::array<double, 3> colour{0.62, 0.64, 0.70};
    if (colours.size() >= which * 3 + 3) colour = {colours[which * 3], colours[which * 3 + 1], colours[which * 3 + 2]};
    t.base = colour;
    t.rgb = lit(colour, cross(t.p.data(), t.p.data() + 3, t.p.data() + 6));
    out.push_back(t);
  }
  return out;
}

// Vertices on one grid cell become one vertex. Triangles that fold flat go. Same input, same output.
std::vector<Tri> merged(const std::vector<Tri>& all, int cells) {
  double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
  for (const Tri& t : all) {
    for (size_t i = 0; i < 9; i += 1) {
      lo[i % 3] = std::min(lo[i % 3], t.p[i]);
      hi[i % 3] = std::max(hi[i % 3], t.p[i]);
    }
  }
  double span = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 1e-6});
  struct Cell {
    double sum[3] = {0, 0, 0};
    int count = 0;
  };
  std::map<long long, Cell> grid;
  auto key_of = [&](const double* p) {
    long long k = 0;
    for (int i = 0; i < 3; i += 1) k = k * (cells + 1) + std::min<long long>(cells, (long long)((p[i] - lo[i]) / span * cells));
    return k;
  };
  for (const Tri& t : all) {
    for (size_t v = 0; v < 3; v += 1) {
      Cell& c = grid[key_of(t.p.data() + v * 3)];
      for (size_t i = 0; i < 3; i += 1) c.sum[i] += t.p[v * 3 + i];
      c.count += 1;
    }
  }
  std::set<std::array<long long, 3>> seen;
  std::vector<Tri> out;
  for (const Tri& t : all) {
    std::array<long long, 3> keys{key_of(t.p.data()), key_of(t.p.data() + 3), key_of(t.p.data() + 6)};
    if (keys[0] == keys[1] || keys[1] == keys[2] || keys[0] == keys[2]) continue;
    std::array<long long, 3> sorted = keys;
    std::sort(sorted.begin(), sorted.end());
    if (!seen.insert(sorted).second) continue;
    Tri m = t;
    for (size_t v = 0; v < 3; v += 1) {
      const Cell& c = grid[keys[v]];
      for (size_t i = 0; i < 3; i += 1) m.p[v * 3 + i] = c.sum[i] / c.count;
    }
    out.push_back(m);
  }
  return out;
}

std::vector<Tri> level_of(const std::vector<Tri>& all, int most) {
  if (int(all.size()) <= most) return all;
  for (int cells = 96; cells >= 2; cells -= 1) {
    std::vector<Tri> out = merged(all, cells);
    if (int(out.size()) <= most) return out;
  }
  return {};
}

// One look from a side and a little above. Clear is index 0. Pixels are 8-bit colours until the palette's made.
std::vector<uint32_t> side_view(const std::vector<Tri>& tris, int size, int view, int views, double reach) {
  const int fine = 3;
  int side = size * fine;
  std::vector<uint32_t> fine_px(size_t(side) * size_t(side), 0);
  std::vector<double> depth(fine_px.size(), -1e30);
  double turn = 2.0 * M_PI * double(view) / double(views);
  double c = std::cos(turn), s = std::sin(turn);
  double lift = 15.0 * M_PI / 180.0, cl = std::cos(lift), sl = std::sin(lift);
  double scale = (double(side) / 2.0 - 1.0) / reach;
  for (const Tri& t : tris) {
    double sx[3], sy[3], sz[3];
    for (size_t k = 0; k < 3; k += 1) {
      double x = t.p[k * 3], y = t.p[k * 3 + 1], z = t.p[k * 3 + 2];
      // The camera stands at this angle round the ship, from behind at view 0.
      double rx = x * c - z * s, rz = x * s + z * c;
      double ry = y * cl - rz * sl, zz = y * sl + rz * cl;
      sx[k] = rx * scale + double(side) / 2.0;
      sy[k] = double(side) / 2.0 - ry * scale;
      sz[k] = zz;
    }
    double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (area == 0) continue;
    int x0 = std::max(int(std::floor(std::min({sx[0], sx[1], sx[2]}))), 0), x1 = std::min(int(std::ceil(std::max({sx[0], sx[1], sx[2]}))), side - 1);
    int y0 = std::max(int(std::floor(std::min({sy[0], sy[1], sy[2]}))), 0), y1 = std::min(int(std::ceil(std::max({sy[0], sy[1], sy[2]}))), side - 1);
    uint32_t colour = 0xFF000000u | uint32_t(t.rgb[0]) | (uint32_t(t.rgb[1]) << 8) | (uint32_t(t.rgb[2]) << 16);
    for (int y = y0; y <= y1; y += 1) {
      for (int x = x0; x <= x1; x += 1) {
        double px = x + 0.5, py = y + 0.5;
        double a0 = ((sx[2] - sx[1]) * (py - sy[1]) - (sy[2] - sy[1]) * (px - sx[1])) / area;
        double a1 = ((sx[0] - sx[2]) * (py - sy[2]) - (sy[0] - sy[2]) * (px - sx[2])) / area;
        double a2 = 1.0 - a0 - a1;
        if (a0 < 0 || a1 < 0 || a2 < 0) continue;
        double z = a0 * sz[0] + a1 * sz[1] + a2 * sz[2];
        size_t at = size_t(y) * size_t(side) + size_t(x);
        if (z < depth[at]) continue;
        depth[at] = z;
        fine_px[at] = colour;
      }
    }
  }
  std::vector<uint32_t> out(size_t(size) * size_t(size), 0);
  for (int y = 0; y < size; y += 1) {
    for (int x = 0; x < size; x += 1) {
      int sum[3] = {0, 0, 0}, covered = 0;
      for (int j = 0; j < fine; j += 1) {
        for (int i = 0; i < fine; i += 1) {
          uint32_t p = fine_px[size_t(y * fine + j) * size_t(side) + size_t(x * fine + i)];
          if (p == 0) continue;
          covered += 1;
          sum[0] += int(p & 255);
          sum[1] += int((p >> 8) & 255);
          sum[2] += int((p >> 16) & 255);
        }
      }
      if (covered * 2 < fine * fine) continue;
      out[size_t(y) * size_t(size) + size_t(x)] = 0xFF000000u | uint32_t(sum[0] / covered) | (uint32_t(sum[1] / covered) << 8) | (uint32_t(sum[2] / covered) << 16);
    }
  }
  return out;
}

// Median cut: split the widest box until there are `count` boxes. Each box's mean is a palette colour.
std::vector<std::array<int, 3>> palette_of(const std::vector<uint32_t>& px, size_t count) {
  std::vector<std::array<int, 3>> colours;
  for (uint32_t p : px) {
    if (p != 0) colours.push_back({int(p & 255), int((p >> 8) & 255), int((p >> 16) & 255)});
  }
  std::vector<std::vector<std::array<int, 3>>> boxes;
  if (!colours.empty()) boxes.push_back(colours);
  auto widest = [](const std::vector<std::array<int, 3>>& box, int& channel) {
    int best = -1;
    for (int c = 0; c < 3; c += 1) {
      int lo = 255, hi = 0;
      for (const auto& v : box) {
        lo = std::min(lo, v[size_t(c)]);
        hi = std::max(hi, v[size_t(c)]);
      }
      if (hi - lo > best) {
        best = hi - lo;
        channel = c;
      }
    }
    return best;
  };
  while (boxes.size() < count) {
    int pick = -1, channel = 0, width = 0;
    for (size_t b = 0; b < boxes.size(); b += 1) {
      int c = 0, w = widest(boxes[b], c);
      if (w > width) {
        width = w;
        pick = int(b);
        channel = c;
      }
    }
    if (pick < 0) break;
    auto& box = boxes[size_t(pick)];
    std::stable_sort(box.begin(), box.end(), [&](const auto& x, const auto& y) { return x[size_t(channel)] < y[size_t(channel)]; });
    std::vector<std::array<int, 3>> upper(box.begin() + long(box.size() / 2), box.end());
    box.resize(box.size() / 2);
    boxes.push_back(std::move(upper));
  }
  std::vector<std::array<int, 3>> out;
  for (const auto& box : boxes) {
    long long sum[3] = {0, 0, 0};
    for (const auto& v : box) {
      for (size_t c = 0; c < 3; c += 1) sum[c] += v[c];
    }
    long long n = (long long)box.size();
    out.push_back({int(sum[0] / n), int(sum[1] / n), int(sum[2] / n)});
  }
  return out;
}

uint16_t machine_colour(const std::string& plat, const std::array<int, 3>& c) {
  // Five bits a channel. A colour of all zero bits is clear on a PS1, so a real colour is never that.
  int r = std::max(c[0] >> 3, 1), g = c[1] >> 3, b = c[2] >> 3;
  if (plat == "n64") return uint16_t((r << 11) | (g << 6) | (b << 1) | 1);
  return uint16_t(r | (g << 5) | (b << 10) | (plat == "saturn" ? 0x8000 : 0));
}

void bake_sheet(const std::string& plat, const std::vector<Tri>& tris, Baked& b) {
  b.reach = 1;
  for (const Tri& t : tris) {
    for (size_t k = 0; k < 3; k += 1) b.reach = std::max(b.reach, std::sqrt(t.p[k * 3] * t.p[k * 3] + t.p[k * 3 + 1] * t.p[k * 3 + 1] + t.p[k * 3 + 2] * t.p[k * 3 + 2]));
  }
  std::vector<uint32_t> all;
  std::vector<std::vector<uint32_t>> looks;
  for (int v = 0; v < b.views; v += 1) {
    looks.push_back(side_view(tris, b.size, v, b.views, b.reach));
    all.insert(all.end(), looks.back().begin(), looks.back().end());
  }
  auto palette = palette_of(all, 15);
  b.palette = {};
  for (size_t i = 0; i < palette.size(); i += 1) b.palette[i + 1] = machine_colour(plat, palette[i]);
  bool high_first = plat == "n64" || plat == "saturn";
  for (const auto& look : looks) {
    for (int y = 0; y < b.size; y += 1) {
      for (int x = 0; x < b.size; x += 2) {
        uint8_t pair = 0;
        for (int i = 0; i < 2; i += 1) {
          uint32_t p = look[size_t(y) * size_t(b.size) + size_t(x + i)];
          int index = 0;
          if (p != 0) {
            long long best = 1LL << 40;
            for (size_t k = 0; k < palette.size(); k += 1) {
              int dr = int(p & 255) - palette[k][0], dg = int((p >> 8) & 255) - palette[k][1], db = int((p >> 16) & 255) - palette[k][2];
              long long d = dr * dr + dg * dg + db * db;
              if (d < best) {
                best = d;
                index = int(k) + 1;
              }
            }
          }
          pair = uint8_t(pair | (index << ((i == 0) == high_first ? 4 : 0)));
        }
        b.pixels.push_back(pair);
      }
    }
  }
}

// --- Textured meshes, when a target's art rules ask for them. ---
// A page is cut in three: the top half for faces that look up or down, and two squares below it for the sides and for
// the front and back. Each triangle takes the face its normal leans to most, so a texel lands where an artist of the
// time would have boxed it, and a lower level samples the same page through its own merged corners.

struct Box {
  double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
};

Box box_of(const std::vector<Tri>& tris) {
  Box b;
  for (const Tri& t : tris) {
    for (size_t i = 0; i < 9; i += 1) {
      b.lo[i % 3] = std::min(b.lo[i % 3], t.p[i]);
      b.hi[i % 3] = std::max(b.hi[i % 3], t.p[i]);
    }
  }
  return b;
}

int face_of(const Tri& t) {
  std::array<double, 3> n = cross(t.p.data(), t.p.data() + 3, t.p.data() + 6);
  double ax = std::abs(n[0]), ay = std::abs(n[1]), az = std::abs(n[2]);
  if (ay >= ax && ay >= az) return 0;
  return ax >= az ? 1 : 2;
}

std::array<double, 2> page_uv(const Box& b, int face, const double* p, int size) {
  auto f = [&](int i) { return (p[i] - b.lo[i]) / std::max(b.hi[i] - b.lo[i], 1e-6); };
  double half = double(size) / 2.0, h = half - 1.0;
  if (face == 0) return {f(0) * double(size - 1), f(2) * h};
  if (face == 1) return {f(2) * h, half + (1.0 - f(1)) * h};
  return {half + f(0) * h, half + (1.0 - f(1)) * h};
}

// The paint of every triangle of the full recipe, drawn flat into its part of the page. 255 is a texel none covers.
// Faces both ways along an axis share texels, so the one a chase camera sees wins, as a box map was painted: the top
// over the bottom, the tail over the nose, and the outermost side. Body axes: y up, z behind the nose.
std::vector<int> page_paint(const std::vector<Tri>& tris, const Box& b, int size) {
  std::vector<int> paint(size_t(size) * size_t(size), 255);
  std::vector<double> best(paint.size(), -1e30);
  for (const Tri& t : tris) {
    int face = face_of(t);
    std::array<double, 3> n = cross(t.p.data(), t.p.data() + 3, t.p.data() + 6);
    int axis = face == 0 ? 1 : face == 1 ? 0 : 2;
    double toward = n[size_t(axis)];
    // Seen side first, then the nearer of it. Sides are mirrored, so there it's the farther out.
    double front = face == 1 ? 1e6 : toward > 0 ? 1e6 : 0;
    double reach[3];
    for (size_t k = 0; k < 3; k += 1) {
      double c = t.p[k * 3 + size_t(axis)];
      reach[k] = face == 1 ? std::abs(c) : toward > 0 ? c : -c;
    }
    double u[3], v[3];
    for (size_t k = 0; k < 3; k += 1) {
      auto at = page_uv(b, face, t.p.data() + k * 3, size);
      u[k] = at[0];
      v[k] = at[1];
    }
    double area = (u[1] - u[0]) * (v[2] - v[0]) - (v[1] - v[0]) * (u[2] - u[0]);
    if (area == 0) continue;
    int x0 = std::max(int(std::floor(std::min({u[0], u[1], u[2]}))), 0), x1 = std::min(int(std::ceil(std::max({u[0], u[1], u[2]}))), size - 1);
    int y0 = std::max(int(std::floor(std::min({v[0], v[1], v[2]}))), 0), y1 = std::min(int(std::ceil(std::max({v[0], v[1], v[2]}))), size - 1);
    for (int y = y0; y <= y1; y += 1) {
      for (int x = x0; x <= x1; x += 1) {
        double px = x + 0.5, py = y + 0.5;
        double a0 = ((u[2] - u[1]) * (py - v[1]) - (v[2] - v[1]) * (px - u[1])) / area;
        double a1 = ((u[0] - u[2]) * (py - v[2]) - (v[0] - v[2]) * (px - u[2])) / area;
        if (a0 < 0 || a1 < 0 || 1.0 - a0 - a1 < 0) continue;
        size_t at = size_t(y) * size_t(size) + size_t(x);
        double score = front + a0 * reach[0] + a1 * reach[1] + (1.0 - a0 - a1) * reach[2];
        if (score < best[at]) continue;
        best[at] = score;
        paint[at] = t.paint;
      }
    }
  }
  return paint;
}

Page bake_page(const std::string& plat, const std::vector<Tri>& tris, const Box& box, const art::Design& d, int seed, const art::TextureRules& rules, int size) {
  art::TexturePage made = art::texture_page(page_paint(tris, box, size), size, d, seed, rules);
  Page page;
  for (size_t i = 0; i < made.palette.size() && i < 16; i += 1) page.palette[i] = machine_colour(plat, {made.palette[i][0], made.palette[i][1], made.palette[i][2]});
  bool high_first = plat == "n64" || plat == "saturn";
  for (size_t i = 0; i + 1 < made.pixels.size(); i += 2) {
    int a = made.pixels[i] & 15, b = made.pixels[i + 1] & 15;
    page.pixels.push_back(uint8_t(high_first ? (a << 4) | b : (b << 4) | a));
  }
  return page;
}

// The page is painted in near-neutral grey, so it carries only the detail: plating, rivets, stripes, glass. Colour is
// the part's, in the vertex, which is how these machines tinted one texture many ways. kNeutral is the page's grey.
const int kNeutral = 232;

// Light a vertex, Gouraud style: the normals of the triangles that meet there and face within 60 degrees of this one,
// against the same fixed sun the flat colours use, times the part's colour. `full` leaves a texel as the page has it.
void shade_level(Level& level, const Box& box, int size, int full) {
  const double sx = 0.40, sy = 0.82, sz = 0.41;
  std::map<std::array<long long, 3>, std::vector<std::array<double, 3>>> at;
  auto key = [](const double* p) { return std::array<long long, 3>{std::llround(p[0] * 64), std::llround(p[1] * 64), std::llround(p[2] * 64)}; };
  std::vector<std::array<double, 3>> normals;
  for (const Tri& t : level.tris) {
    normals.push_back(cross(t.p.data(), t.p.data() + 3, t.p.data() + 6));
    for (size_t k = 0; k < 3; k += 1) at[key(t.p.data() + k * 3)].push_back(normals.back());
  }
  level.uv.clear();
  level.shade.clear();
  for (size_t i = 0; i < level.tris.size(); i += 1) {
    const Tri& t = level.tris[i];
    const std::array<double, 3>& own = normals[i];
    std::array<uint8_t, 6> uv{};
    std::array<uint8_t, 9> shade{};
    int face = face_of(t);
    for (size_t k = 0; k < 3; k += 1) {
      auto st = page_uv(box, face, t.p.data() + k * 3, size);
      uv[k * 2] = uint8_t(std::clamp(int(std::lround(st[0])), 0, size - 1));
      uv[k * 2 + 1] = uint8_t(std::clamp(int(std::lround(st[1])), 0, size - 1));
      double n[3] = {0, 0, 0};
      for (const auto& o : at[key(t.p.data() + k * 3)]) {
        double same = o[0] * own[0] + o[1] * own[1] + o[2] * own[2];
        // A face seen from its back is the same flat plate; the sun is two-sided, as in lit().
        if (std::abs(same) < 0.5) continue;
        double sign = same < 0 ? -1.0 : 1.0;
        for (int c = 0; c < 3; c += 1) n[c] += sign * o[size_t(c)];
      }
      double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      double dot = len == 0 ? 1.0 : std::abs(n[0] * sx + n[1] * sy + n[2] * sz) / len;
      double light = (0.42 + 0.58 * dot) * double(full) * 255.0 / double(kNeutral);
      for (size_t c = 0; c < 3; c += 1) shade[k * 3 + c] = uint8_t(std::clamp(int(light * t.base[c] + 0.5), 8, 255));
    }
    level.uv.push_back(uv);
    level.shade.push_back(shade);
  }
}

std::string numbers(const std::vector<int>& values) {
  std::string out;
  size_t line = 0;
  for (int v : values) {
    out += std::to_string(v) + ",";
    if ((line += 1) % 32 == 0) out += "\n";
  }
  return out.empty() ? "0" : out;
}

struct Art {
  std::vector<Level> meshes;
  std::vector<Baked> sheets;
  std::vector<Page> pages;
  int page_size = 0;  // 0: flat triangles with their light baked in.
  long long texture_bytes = 0;
  int most_near = 0, most_mesh_tris = 0;
};

// Two files: sheets.c holds the data once, and sheets.h says what's there.
std::string sheets_header(const Art& art) {
  int size = art.sheets.empty() ? 32 : art.sheets[0].size;
  std::string out = "// Generated by molten: each `fix ... mesh:` level and `view:` sheet, from the real recipe.\n";
  out += "#define MESH_COUNT " + std::to_string(art.meshes.size()) + "\n#define SHEET_COUNT " + std::to_string(art.sheets.size()) + "\n#define SHEET_SIZE " + std::to_string(size) + "\n#define SHEET_BYTES " + std::to_string(size * size / 2) + "\n";
  out += "extern const struct rt_mesh meshes[];\nextern const uint8_t sheet_px[];\nextern const uint32_t sheet_px_size;\nextern const uint16_t sheet_pal[][16];\nextern const uint32_t sheet_at[];\nextern const uint8_t sheet_views[];\nextern const int16_t sheet_reach[];\nextern const int8_t sheet_near[];\nextern const int8_t sheet_far[];\n";
  if (art.page_size > 0) {
    out += "#define RT_TEXTURED 1\n#define PAGE_COUNT " + std::to_string(art.pages.size()) + "\n#define PAGE_SIZE " + std::to_string(art.page_size) + "\n#define PAGE_BYTES " + std::to_string(art.page_size * art.page_size / 2) + "\n";
    out += "extern const uint8_t page_px[];\nextern const uint16_t page_pal[][16];\n";
  }
  return out;
}

std::string sheets_data(const Art& art) {
  std::string out = "#include \"rt.h\"\n#include \"sheets.h\"\n";
  std::string table;
  for (size_t i = 0; i < art.meshes.size(); i += 1) {
    const Level& level = art.meshes[i];
    std::vector<int> xyz, rgb, uv, shade;
    for (const Tri& t : level.tris) {
      for (double v : t.p) xyz.push_back(int(std::lround(v * 16.0)));
      for (uint8_t v : t.rgb) rgb.push_back(v);
    }
    for (const auto& u : level.uv) uv.insert(uv.end(), u.begin(), u.end());
    for (const auto& l : level.shade) shade.insert(shade.end(), l.begin(), l.end());
    std::string n = std::to_string(i);
    out += "static const int16_t mesh" + n + "_xyz[] = {\n" + numbers(xyz) + "};\nstatic const uint8_t mesh" + n + "_rgb[] = {\n" + numbers(rgb) + "};\n";
    std::string textured = "0, 0, -1";
    if (level.page >= 0) {
      out += "static const uint8_t mesh" + n + "_uv[] = {\n" + numbers(uv) + "};\nstatic const uint8_t mesh" + n + "_shade[] = {\n" + numbers(shade) + "};\n";
      textured = "mesh" + n + "_uv, mesh" + n + "_shade, " + std::to_string(level.page);
    }
    table += "{mesh" + n + "_xyz, mesh" + n + "_rgb, " + std::to_string(level.tris.size()) + ", " + textured + "},\n";
  }
  out += "const struct rt_mesh meshes[] = {\n" + (table.empty() ? std::string("{0, 0, 0, 0, 0, -1}") : table) + "};\n";
  if (art.page_size > 0) {
    std::vector<int> px;
    std::string pals;
    for (const Page& page : art.pages) {
      px.insert(px.end(), page.pixels.begin(), page.pixels.end());
      pals += "{";
      for (uint16_t c : page.palette) pals += std::to_string(c) + ",";
      pals += "},\n";
    }
    out += "const uint8_t page_px[] __attribute__((aligned(16))) = {\n" + numbers(px) + "};\nconst uint16_t page_pal[][16] __attribute__((aligned(16))) = {\n" + pals + "};\n";
  }
  std::vector<int> px, at, views, reach, near, far;
  std::string palettes;
  for (const Baked& s : art.sheets) {
    at.push_back(int(px.size()));
    views.push_back(s.views);
    reach.push_back(int(s.reach * 16.0));
    near.push_back(s.near);
    far.push_back(s.far);
    px.insert(px.end(), s.pixels.begin(), s.pixels.end());
    palettes += "{";
    for (uint16_t c : s.palette) palettes += std::to_string(c) + ",";
    palettes += "},\n";
  }
  out += "const uint8_t sheet_px[] __attribute__((aligned(16))) = {\n" + numbers(px) + "};\nconst uint32_t sheet_px_size = " + std::to_string(px.size()) + ";\n";
  out += "const uint16_t sheet_pal[][16] __attribute__((aligned(16))) = {\n" + palettes + "};\n";
  out += "const uint32_t sheet_at[] = {" + numbers(at) + "};\nconst uint8_t sheet_views[] = {" + numbers(views) + "};\nconst int16_t sheet_reach[] = {" + numbers(reach) + "};\n";
  out += "const int8_t sheet_near[] = {" + numbers(near) + "};\nconst int8_t sheet_far[] = {" + numbers(far) + "};\n";
  return out;
}

int bake_art(const std::string& entry, const std::string& plat, const JsonValue& rules, Project& project, const Args& a, Art& art) {
  std::string target = active_target(), fix = active_fix();
  const JsonValue* texture = rules.find("texture");
  art::TextureRules texture_rules = art::texture_rules(texture);
  if (texture != nullptr) art.page_size = std::clamp(int(texture->num("page", 64)), 16, 128);
  // Gouraud light that leaves a texel as it is: 128 on a PS1's texture blend, the full 255 on the N64's combiner.
  const int full = plat == "ps1" ? 128 : 255;
  for (const SpriteFix& f : project.sprites) {
    std::vector<float> floats;
    std::vector<double> colours;
    // The art is the real recipe of the full game, so it's read with no cut applied.
    set_active_target("");
    set_active_fix("");
    int code = recipe_mesh(entry, f.recipe, f.args, a, floats, colours);
    set_active_target(target);
    set_active_fix(fix);
    if (code != 0) return code;
    std::vector<Tri> tris = read_art(floats, colours);
    const Box box = box_of(tris);
    int page = -1;
    if (art.page_size > 0 && (f.mesh > 0 || f.far > 0)) {
      int seed = 0;
      for (const auto& [name, value] : f.args) {
        if (name == "seed") seed = std::atoi(value.c_str());
      }
      page = int(art.pages.size());
      art::Design grey;
      grey.hull = grey.trim = grey.glow = {kNeutral, kNeutral, kNeutral};
      art.pages.push_back(bake_page(plat, tris, box, grey, seed, texture_rules, art.page_size));
      art.texture_bytes += (long long)art.pages.back().pixels.size() + 32;
    }
    auto textured = [&](Level& level) {
      if (page < 0) return;
      level.page = page;
      shade_level(level, box, art.page_size, full);
    };
    Baked b;
    b.name = f.name;
    b.views = f.view == "four" ? 4 : f.view == "eight" ? 8 : f.view == "sixteen" ? 16 : 1;
    b.size = f.size;
    if (f.mesh > 0) {
      Level near;
      near.tris = level_of(tris, f.mesh);
      if (near.tris.empty()) return tool_error(Code::MOL0517, entry, f.name + " won't reach " + std::to_string(f.mesh) + " triangles", a.json);
      textured(near);
      b.near = int(art.meshes.size());
      art.most_mesh_tris = std::max(art.most_mesh_tris, int(near.tris.size()));
      art.meshes.push_back(std::move(near));
    }
    if (f.far > 0) {
      Level far;
      far.tris = level_of(tris, f.far);
      if (far.tris.empty()) return tool_error(Code::MOL0517, entry, f.name + " won't reach " + std::to_string(f.far) + " triangles", a.json);
      textured(far);
      b.far = int(art.meshes.size());
      art.meshes.push_back(std::move(far));
    }
    bake_sheet(plat, tris, b);
    art.texture_bytes += (long long)b.pixels.size() + 32;
    art.sheets.push_back(std::move(b));
  }
  return -1;
}

std::string replay_header(const JsonValue* replay, int frames, int stride, long long save_bytes) {
  if (replay == nullptr) return "// No replay: the pad plays.\n";
  std::string at, values;
  int count = 0;
  if (const JsonValue* inputs = replay->find("inputs")) {
    for (const JsonValue& j : inputs->items) {
      at += std::to_string(j.num("frame")) + ",";
      values += j.find("value")->text + ",";
      count += 1;
    }
  }
  std::string out = "#define MOLTEN_FRAMES " + std::to_string(frames) + "\n#define MOLTEN_STRIDE " + std::to_string(stride) + "\n#define MOLTEN_INPUTS " + std::to_string(count) + "\n#define MOLTEN_SAVE_BYTES " + std::to_string(save_bytes) + "\n";
  out += "static const uint16_t replay_frames[] = {" + (count == 0 ? std::string("0") : at) + "};\nstatic const uint8_t replay_values[] = {" + (count == 0 ? std::string("0") : values) + "};\n";
  return out;
}

// A checkpoint field by field, low byte first: these machines pad structs, and two of them are big-endian.
std::string fields_text(const LoweredC& c, long long& bytes) {
  std::string out = "\nvoid molten_fields(void) {\n  rt_put32(w_tick);\n";
  bytes = 4;
  auto column = [&](const CColumn& col, const std::string& row) {
    std::string f = row + col.name;
    bool scalar = col.type != "bytes" && col.type.rfind("[", 0) != 0 && (col.size == 1 || col.size == 2 || col.size == 4);
    if (!scalar) {
      std::string line;
      for (int i = 0; i < col.size; i += 1) line += "rt_put8(" + f + "[" + std::to_string(i) + "]); ";
      return line + "\n";
    }
    return "rt_put" + std::to_string(col.size * 8) + "((uint" + std::to_string(col.size * 8) + "_t)" + f + ");\n";
  };
  for (const CTable& t : c.tables) {
    long long width = 0;
    for (const CColumn& col : t.columns) width += col.size;
    if (t.state) {
      for (const CColumn& col : t.columns) out += "  " + column(col, "s_" + t.name + ".");
      bytes += width;
      continue;
    }
    out += "  {\n    uint8_t a;\n    rt_put8(n_" + t.name + ");\n    for (a = 0; a < " + std::to_string(t.keep) + "; a += 1) {\n";
    for (const CColumn& col : t.columns) out += "      " + column(col, "t_" + t.name + "[a].");
    out += "    }\n  }\n";
    bytes += 1 + width * t.keep;
  }
  return out + "}\n";
}

struct Built {
  LoweredC lowered;
  Art art;
  Compiled machine;
  long long tris = 0;
};

struct Job {
  const TargetProfile& target;
  const Pack* pack;
  const Builder& builder;
};

int build_cut(const Job& job, const std::string& entry, const fs::path& dir, Project& project, const std::map<const Decl*, Fitted>& plan, const JsonValue* replay, const Args& a, Built& b) {
  std::error_code ec;
  fs::create_directories(dir, ec);
  b.lowered = lower_c(project, plan);
  if (!b.lowered.problems.empty()) {
    Diagnostics found;
    for (const CProblem& p : b.lowered.problems) found.add(p.code, p.span, p.message);
    return report(all_errors(project, found), a.json, "error", false);
  }
  const std::string plat = job.target.machine.count("plat") != 0 ? job.target.machine.at("plat") : job.target.id;
  int code = bake_art(entry, plat, job.target.art, project, a, b.art);
  if (code != -1) return code;
  int size = b.art.sheets.empty() ? 32 : b.art.sheets[0].size;
  for (const Baked& s : b.art.sheets) {
    if (s.size != size) return tool_error(Code::MOL0515, entry, "every sheet of a build is one size", a.json);
  }
  std::string seed = replay != nullptr ? std::to_string(replay->num("seed")) : "7";
  int frames = replay != nullptr ? int(replay->num("frames")) : 0;
  if (!a.opt("frames").empty()) frames = std::atoi(a.opt("frames").c_str());
  int stride = std::atoi(a.opt("stride", "32").c_str());
  long long checkpoint = 0;
  std::string fields = fields_text(b.lowered, checkpoint);
  std::ofstream(dir / "game.c", std::ios::binary) << "#define MOLTEN_SEED " << seed << "UL\n" << b.lowered.text << fields;
  std::ofstream(dir / "rt.h", std::ios::binary) << kEarlyHeader;
  std::ofstream(dir / "rt.c", std::ios::binary) << early_defines(plat) << kEarlyCommon;
  std::ofstream(dir / "plat.c", std::ios::binary) << early_defines(plat) << early_plat_source(plat);
  std::ofstream(dir / "sheets.h", std::ios::binary) << sheets_header(b.art);
  std::ofstream(dir / "sheets.c", std::ios::binary) << sheets_data(b.art);
  std::ofstream(dir / "replay.h", std::ios::binary) << replay_header(replay, frames, stride, checkpoint * (frames / stride + 2));
  JsonValue manifest;
  manifest.set("schema") = json_text("molten-cut@1");
  manifest.set("entry") = json_text(base_name(entry));
  manifest.set("frames") = json_number(frames);
  manifest.set("stride") = json_number(stride);
  JsonValue& tables = manifest.set("tables");
  tables.kind = JsonValue::Arr;
  for (const CTable& t : b.lowered.tables) {
    JsonValue v;
    v.set("name") = json_text(t.name);
    v.set("keep") = json_number(t.keep);
    v.set("state").kind = JsonValue::Bool;
    v.set("state").yes = t.state;
    JsonValue& columns = v.set("columns");
    columns.kind = JsonValue::Arr;
    for (const CColumn& c : t.columns) {
      JsonValue col;
      col.set("name") = json_text(c.name);
      col.set("type") = json_text(c.type);
      col.set("size") = json_number(c.size);
      columns.items.push_back(col);
    }
    tables.items.push_back(v);
  }
  JsonValue& levels = manifest.set("sheets");
  levels.kind = JsonValue::Arr;
  for (const Baked& s : b.art.sheets) {
    JsonValue v;
    v.set("name") = json_text(s.name);
    v.set("views") = json_number(s.views);
    v.set("near") = json_number(s.near < 0 ? 0 : (long long)b.art.meshes[size_t(s.near)].tris.size());
    v.set("far") = json_number(s.far < 0 ? 0 : (long long)b.art.meshes[size_t(s.far)].tris.size());
    levels.items.push_back(v);
  }
  std::ofstream(dir / "cut.json", std::ios::binary) << write_json(manifest, true) << "\n";
  return job.builder.compile(dir.string(), entry, job.target, job.pack, b.machine, a);
}

struct Limit {
  std::string name;
  long long used = 0, budget = 0;
  std::string how;
};

struct Planned {
  std::map<const Decl*, Fitted> plan;
  std::vector<CPiece> pieces;
  std::vector<Limit> limits;
};

long long keeps_of(const LoweredC& c, const std::string& path) {
  std::string kind = path.substr(0, path.find(':'));
  for (const CTable& t : c.tables) {
    if (t.name == kind) return t.keep;
  }
  return 1;
}

bool is_model(const CPiece& p) { return p.path.find("model(") != std::string::npos; }

// The worst frame: every row of every model line at its nearest level. Lines lower as they do on every target, lowest
// rank of detail, then feature, until the triangles fit.
int plan_fit(const Job& job, const std::string& entry, Project& project, const Args& a, Planned& out) {
  fs::path dir = fs::temp_directory_path() / ("molten-fit-" + std::to_string(::getpid()));
  std::error_code ec;
  fs::remove_all(dir, ec);
  Built all;
  int code = build_cut(job, entry, dir, project, {}, nullptr, a, all);
  fs::remove_all(dir, ec);
  if (code != -1) return code;
  out.pieces = all.lowered.pieces;
  auto limit = [&](const char* name) { auto at = job.target.budgets.find(name); return at == job.target.budgets.end() ? 0LL : at->second; };
  long long budget = a.opt("budget").empty() ? limit("tris") : std::strtoll(a.opt("budget").c_str(), nullptr, 10);
  long long each = all.art.most_mesh_tris;
  long long used = 0;
  for (const CPiece& p : out.pieces) {
    if (is_model(p)) used += keeps_of(all.lowered, p.path) * each;
  }
  std::vector<CPiece*> queue;
  for (int weight : {4, 3, 2, 1}) {
    std::vector<CPiece*> these;
    for (CPiece& p : out.pieces) {
      if (p.weight == weight && is_model(p)) these.push_back(&p);
    }
    std::stable_sort(these.begin(), these.end(), [](const CPiece* x, const CPiece* y) { return x->rank < y->rank; });
    queue.insert(queue.end(), these.begin(), these.end());
  }
  for (size_t i = 0; i < queue.size() && used > budget; i += 1) {
    CPiece& p = *queue[i];
    used -= keeps_of(all.lowered, p.path) * each;
    out.plan[p.line] = p.lowers_to.empty() ? Fitted::Dropped : Fitted::Lowered;
  }
  out.limits = {
      {"rom", all.machine.rom, limit("rom"), "bytes of the built image"},
      {"ram", all.machine.ram, limit("ram"), "bytes of data and bss, from the linked program"},
      {"texture", all.art.texture_bytes, limit("texture"), "bytes of eight-view sheets, mesh texture pages and their palettes"},
      {"tris", used, budget, "triangles of the worst frame, keep times the largest level"},
  };
  return -1;
}

}  // namespace

int run_build_early3d(const TargetProfile& t, const Pack* pack, const Builder& builder, const Args& a) {
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  std::string entry = a.plain[0];
  const std::string cut = find_class(t.cls)->cut;
  Job job{t, pack, builder};
  Project project;
  int code = 0;
  if (!load_target_cut(entry, t, "", project, a, code)) return code;
  JsonValue replay;
  bool has_replay = !a.opt("replay").empty();
  if (has_replay) {
    if (!parse_json(read_file(a.opt("replay")), replay)) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't JSON", a.json);
    if (replay.str("target") != cut) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't a replay of the " + cut + " cut", a.json);
    if (const JsonValue* inputs = replay.find("inputs")) {
      for (const JsonValue& j : inputs->items) {
        if (j.str("set") != "input.pad") return tool_error(Code::MOL0602, a.opt("replay"), "a console's replay holds only input.pad", a.json);
      }
    }
  }
  Planned planned;
  code = plan_fit(job, entry, project, a, planned);
  if (code != -1) return code;
  for (const Limit& l : planned.limits) {
    if (l.used > l.budget) return tool_error(Code::MOL0517, entry, l.name + " is " + std::to_string(l.used) + " of " + std::to_string(l.budget) + " " + l.how, a.json);
  }
  Built built;
  code = build_cut(job, entry, a.out, project, planned.plan, has_replay ? &replay : nullptr, a, built);
  if (code != -1) return code;
  JsonValue out;
  out.set("ok").kind = JsonValue::Bool;
  out.set("ok").yes = true;
  out.set("rom") = json_text(built.machine.artifact);
  out.set("romBytes") = json_number((long long)fs::file_size(built.machine.artifact));
  out.set("usedBytes") = json_number(built.machine.rom);
  out.set("ram") = json_number(built.machine.ram);
  if (a.json) std::puts(write_json(out).c_str());
  else std::printf("%s: %lld bytes, %lld of RAM\n", built.machine.artifact.c_str(), built.machine.rom, built.machine.ram);
  return 0;
}

int run_fit_early3d(const TargetProfile& t, const Pack* pack, const Builder& builder, const Args& a) {
  std::string entry = a.plain[0];
  Job job{t, pack, builder};
  Project project;
  int code = 0;
  if (!load_target_cut(entry, t, "", project, a, code)) return code;
  Planned planned;
  code = plan_fit(job, entry, project, a, planned);
  if (code != -1) return code;
  for (const Limit& l : planned.limits) {
    if (l.used > l.budget) return tool_error(l.name == "tris" ? Code::MOL0512 : Code::MOL0517, entry, l.name + " is " + std::to_string(l.used) + " of " + std::to_string(l.budget) + " " + l.how, a.json);
  }
  JsonValue out;
  out.set("target") = json_text(t.id);
  out.set("cut") = json_text(find_class(t.cls)->cut);
  out.set("unit") = json_text("measured on the build: bytes from " + builder.name + ", the rest as named");
  JsonValue& limits = out.set("limits");
  limits.kind = JsonValue::Arr;
  for (const Limit& l : planned.limits) {
    JsonValue v;
    v.set("name") = json_text(l.name);
    v.set("used") = json_number(l.used);
    v.set("budget") = json_number(l.budget);
    v.set("room") = json_number(l.budget - l.used);
    v.set("how") = json_text(l.how);
    limits.items.push_back(v);
  }
  JsonValue cycles;
  const long long lines = t.budgets.count("lines") != 0 ? t.budgets.at("lines") : 0;
  cycles.set("name") = json_text("lines");
  cycles.set("budget") = json_number(lines);
  cycles.set("how") = json_text("scanlines a tick and draw take, the worst of an emulator replay");
  if (!a.opt("measured").empty()) {
    JsonValue measured;
    if (!parse_json(read_file(a.opt("measured")), measured)) return tool_error(Code::MOL0602, a.opt("measured"), "this isn't JSON", a.json);
    cycles.set("used") = json_number(measured.num("mostLines"));
    cycles.set("room") = json_number(lines - measured.num("mostLines"));
  } else {
    cycles.set("used");
    cycles.set("note") = json_text("unmeasured: pass --measured with a replay's report");
  }
  limits.items.push_back(cycles);
  for (const char* state : {"kept", "lowered", "dropped"}) {
    JsonValue& list = out.set(state);
    list.kind = JsonValue::Arr;
    for (const CPiece& p : planned.pieces) {
      auto hit = planned.plan.find(p.line);
      std::string now = hit == planned.plan.end() ? "kept" : hit->second == Fitted::Lowered ? "lowered" : "dropped";
      if (now != state) continue;
      JsonValue v;
      v.set("path") = json_text(p.path);
      v.set("tier") = json_text(p.tier);
      v.set("weight") = json_number(p.weight);
      v.set("rank") = json_number(p.rank);
      if (!p.lowers_to.empty()) v.set("else") = json_text(p.lowers_to);
      list.items.push_back(v);
    }
  }
  std::vector<CBetween> sums = lower_c(project, planned.plan).between;
  JsonValue& between = out.set("between");
  between.kind = JsonValue::Arr;
  for (const CBetween& c : sums) {
    JsonValue v;
    v.set("bits") = json_number(c.bits);
    v.set("count") = json_number(c.count);
    between.items.push_back(v);
  }
  if (a.json) {
    std::puts(write_json(out).c_str());
    return 0;
  }
  std::printf("in between: %s\n", between_text(sums).c_str());
  for (const JsonValue& l : out.find("limits")->items) std::printf("%-9s %s of %s %s\n", l.str("name").c_str(), l.find("used") != nullptr && l.find("used")->kind == JsonValue::Num ? l.find("used")->text.c_str() : "?", l.find("budget")->text.c_str(), l.str("how").c_str());
  std::printf("kept %zu, lowered %zu, dropped %zu\n", out.find("kept")->items.size(), out.find("lowered")->items.size(), out.find("dropped")->items.size());
  for (const char* state : {"lowered", "dropped"}) {
    for (const JsonValue& p : out.find(state)->items) std::printf("  %s %s\n", state, p.str("path").c_str());
  }
  return 0;
}


namespace {

// A machine colour back to RGB: the N64's RGBA5551, or the PS1 and Saturn's five bits a channel from the bottom.
art::Rgb rgb_of(const std::string& plat, uint16_t c) {
  auto up5 = [](int v) { return (v << 3) | (v >> 2); };
  if (plat == "n64") return {up5((c >> 11) & 31), up5((c >> 6) & 31), up5((c >> 1) & 31)};
  return {up5(c & 31), up5((c >> 5) & 31), up5((c >> 10) & 31)};
}

// Packed 4-bit indices and sixteen machine colours, as a picture. Index 0 is clear on a sheet, and solid on a page.
std::vector<Rgba> unpack(const std::string& plat, const std::vector<uint8_t>& packed, const std::array<uint16_t, 16>& palette, bool clear) {
  bool high_first = plat == "n64" || plat == "saturn";
  std::vector<Rgba> out;
  for (uint8_t pair : packed) {
    for (int half = 0; half < 2; half += 1) {
      int k = (half == 0) == high_first ? pair >> 4 : pair & 15;
      art::Rgb c = rgb_of(plat, palette[size_t(k)]);
      out.push_back({c[0], c[1], c[2], clear && k == 0 ? 0 : 255});
    }
  }
  return out;
}

JsonValue numbers(const std::vector<long long>& v) {
  JsonValue out;
  out.kind = JsonValue::Arr;
  for (long long n : v) out.items.push_back(json_number(n));
  return out;
}

// A mesh level for the editor to turn and draw as the machine would: positions in thousandths, the flat colour each
// triangle had before, and with texture rules its place on the page and a light a vertex.
JsonValue mesh_of(const Level& level, const std::string& name) {
  JsonValue out;
  out.set("name") = json_text(name);
  out.set("tris") = json_number((long long)level.tris.size());
  std::vector<long long> p, rgb, uv, shade;
  for (size_t i = 0; i < level.tris.size(); i += 1) {
    const Tri& t = level.tris[i];
    for (double v : t.p) p.push_back(std::llround(v * 1000));
    for (uint8_t v : t.rgb) rgb.push_back(v);
    if (level.page >= 0 && i < level.uv.size()) {
      for (uint8_t v : level.uv[i]) uv.push_back(v);
      for (uint8_t v : level.shade[i]) shade.push_back(v);
    }
  }
  out.set("p") = numbers(p);
  out.set("rgb") = numbers(rgb);
  if (level.page >= 0) {
    out.set("page") = json_number(level.page);
    out.set("uv") = numbers(uv);
    out.set("shade") = numbers(shade);
  }
  return out;
}

}  // namespace

int art_of_early3d(const TargetProfile& t, const std::string& entry, const Args& a, JsonValue& out) {
  Project project;
  int code = 0;
  if (!load_target_cut(entry, t, "", project, a, code)) return code;
  report_sections(project, out);
  const std::string plat = t.machine.count("plat") != 0 ? t.machine.at("plat") : t.id;
  for (int after = 0; after < 2; after += 1) {
    const JsonValue none;
    Art art;
    code = bake_art(entry, plat, after != 0 ? t.art : none, project, a, art);
    if (code != -1) return code;
    JsonValue& side = out.set(after != 0 ? "after" : "before");
    side.set("full") = json_number(plat == "ps1" ? 128 : 255);
    side.set("textureBytes") = json_number(art.texture_bytes);
    JsonValue& sprites = side.set("sprites");
    sprites.kind = JsonValue::Arr;
    JsonValue& meshes = side.set("meshes");
    meshes.kind = JsonValue::Arr;
    // What each adds to the build, as sheets.c holds it: packed pixels and a palette, a mesh's vertices, colours and uvs.
    auto mesh_bytes = [](const Level& l) {
      long long n = (long long)l.uv.size() * 6 + (long long)l.shade.size() * 9;
      for (const Tri& t : l.tris) n += (long long)t.p.size() * 2 + (long long)t.rgb.size();
      return n;
    };
    long long bake = 0;
    for (const Baked& b : art.sheets) {
      sprites.items.push_back(art_picture(b.name, b.size, b.size * b.views, unpack(plat, b.pixels, b.palette, true)));
      sprites.items.back().set("views") = json_number(b.views);
      sprites.items.back().set("bytes") = json_number((long long)b.pixels.size() + 32);
      bake += (long long)b.pixels.size() + 32;
      for (int at : {b.near, b.far}) {
        if (at < 0) continue;
        meshes.items.push_back(mesh_of(art.meshes[size_t(at)], at == b.near ? b.name : b.name + " far"));
        meshes.items.back().set("bytes") = json_number(mesh_bytes(art.meshes[size_t(at)]));
        bake += mesh_bytes(art.meshes[size_t(at)]);
      }
    }
    for (const Page& p : art.pages) bake += (long long)p.pixels.size() + 32;
    side.set("bakeBytes") = json_number(bake);
    JsonValue& pages = side.set("pages");
    pages.kind = JsonValue::Arr;
    for (size_t i = 0; i < art.pages.size(); i += 1) pages.items.push_back(art_picture(art.sheets.size() > i ? art.sheets[i].name : "page", art.page_size, art.page_size, unpack(plat, art.pages[i].pixels, art.pages[i].palette, false)));
  }
  return -1;
}

}  // namespace molten
