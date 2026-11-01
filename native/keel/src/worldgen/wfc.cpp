// packages/worldgen/src/wfc.ts.
#include <algorithm>
#include <bit>
#include <cmath>
#include <deque>
#include <limits>
#include <map>

#include "keel/dmath.hpp"
#include "keel/worldgen_dungeon.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;

namespace {
constexpr std::array<int, 4> DX{0, 1, 0, -1}, DY{-1, 0, 1, 0};
void set_bit(std::vector<std::uint32_t>& row, int b) { row[at(b >> 5)] |= 1u << (b & 31); }
int words_for(int count) { return (count + 31) / 32; }
}  // namespace

WfcModel tiled_model(std::span<const WfcTile> tiles) {
  WfcModel m;
  m.count = static_cast<int>(tiles.size());
  m.words = words_for(m.count);
  for (auto& d : m.allowed) d.assign(tiles.size(), std::vector<std::uint32_t>(at(m.words)));
  static constexpr std::array<std::size_t, 4> opp{2, 3, 0, 1};
  for (int a = 0; a < m.count; ++a)
    for (int b = 0; b < m.count; ++b)
      for (std::size_t d = 0; d < 4; ++d)
        if (tiles[at(a)].edges[d] == tiles[at(b)].edges[opp[d]]) set_bit(m.allowed[d][at(a)], b);
  for (const WfcTile& t : tiles) {
    m.weights.push_back(t.weight);
    m.names.push_back(t.name);
  }
  return m;
}

std::vector<WfcTile> edge_tiles(std::span<const WfcPattern> patterns) {
  std::vector<WfcTile> out;
  const auto rot = [](const std::vector<std::string>& rows) {
    const std::size_t n = rows.size();
    std::vector<std::string> q(n, std::string(n, ' '));
    for (std::size_t y = 0; y < n; ++y)
      for (std::size_t x = 0; x < n; ++x) q[y][x] = rows[n - 1 - x][y];
    return q;
  };
  for (const WfcPattern& p : patterns) {
    std::vector<std::vector<std::string>> variants;
    std::vector<std::string> rows = p.rows;
    const int turns = p.rotate ? 4 : 1;
    for (int r = 0; r < turns; ++r) {
      if (std::find(variants.begin(), variants.end(), rows) == variants.end()) variants.push_back(rows);
      rows = rot(rows);
    }
    for (std::size_t r = 0; r < variants.size(); ++r) {
      const std::vector<std::string>& v = variants[r];
      const std::size_t n = v.size();
      std::string east, west;
      for (const std::string& row : v) {
        east += row[n - 1];
        west += row[0];
      }
      out.push_back({variants.size() > 1 ? p.name + "." + std::to_string(r) : p.name, p.weight / static_cast<double>(variants.size()), {v[0], east, v[n - 1], west}, v});
    }
  }
  return out;
}

WfcModel overlapping_model(std::span<const std::uint8_t> sample, int sw, int sh, const OverlapOptions& o) {
  const int N = o.N;
  using Pattern = std::vector<std::uint8_t>;
  const auto cell = [&](int x, int y) { return sample[at(((y + sh) % sh) * sw + ((x + sw) % sw))]; };
  std::map<Pattern, int> index;
  std::vector<Pattern> patterns;
  std::vector<double> counts;
  const auto rotate = [N](const Pattern& p) {
    Pattern q(at(N * N));
    for (int y = 0; y < N; ++y)
      for (int x = 0; x < N; ++x) q[at(y * N + x)] = p[at((N - 1 - x) * N + y)];
    return q;
  };
  const auto reflect = [N](const Pattern& p) {
    Pattern q(at(N * N));
    for (int y = 0; y < N; ++y)
      for (int x = 0; x < N; ++x) q[at(y * N + x)] = p[at(y * N + N - 1 - x)];
    return q;
  };
  const int ymax = o.periodic ? sh : sh - N + 1, xmax = o.periodic ? sw : sw - N + 1;
  for (int y = 0; y < ymax; ++y)
    for (int x = 0; x < xmax; ++x) {
      Pattern base(at(N * N));
      for (int dy = 0; dy < N; ++dy)
        for (int dx = 0; dx < N; ++dx) base[at(dy * N + dx)] = cell(x + dx, y + dy);
      std::vector<Pattern> vs{base};
      for (int i = 1; i < 8; ++i) vs.push_back(i % 2 ? reflect(vs[at(i - 1)]) : rotate(vs[at(i - 2)]));
      for (int i = 0; i < o.symmetry; ++i) {
        const auto it = index.find(vs[at(i)]);
        if (it == index.end()) {
          index.emplace(vs[at(i)], static_cast<int>(patterns.size()));
          patterns.push_back(vs[at(i)]);
          counts.push_back(1);
        } else {
          counts[at(it->second)] += 1;
        }
      }
    }
  WfcModel m;
  m.count = static_cast<int>(patterns.size());
  m.words = words_for(m.count);
  m.N = N;
  const auto agree = [N](const Pattern& a, const Pattern& b, int dx, int dy) {
    for (int y = std::max(0, dy); y < std::min(N, N + dy); ++y)
      for (int x = std::max(0, dx); x < std::min(N, N + dx); ++x)
        if (a[at(y * N + x)] != b[at((y - dy) * N + (x - dx))]) return false;
    return true;
  };
  for (std::size_t d = 0; d < 4; ++d)
    for (const Pattern& a : patterns) {
      std::vector<std::uint32_t> bits(at(m.words));
      for (int j = 0; j < m.count; ++j)
        if (agree(a, patterns[at(j)], DX[d], DY[d])) set_bit(bits, j);
      m.allowed[d].push_back(std::move(bits));
    }
  m.weights = counts;
  for (const Pattern& p : patterns) m.names.push_back(std::to_string(p[0]));
  m.patterns = std::move(patterns);
  return m;
}

WfcResult solve_wfc(const WfcModel& model, const WfcOptions& opts) {
  const int W = opts.width, H = opts.height, T = model.count, Wd = model.words, N = W * H;
  const std::vector<double>& weights = model.weights;
  const int steps = opts.steps.value_or(8 * N), max_back = opts.max_backtracks.value_or(2000), depth_cap = opts.depth.value_or(64);
  std::vector<std::uint32_t> dom(at(N * Wd));
  std::vector<std::uint32_t> full(at(Wd));
  for (int t = 0; t < T; ++t) set_bit(full, t);
  for (int c = 0; c < N; ++c) std::copy(full.begin(), full.end(), dom.begin() + c * Wd);
  const int seed = opts.seed;
  Rng f(seed);
  std::vector<double> log_w;
  for (const double w : weights) log_w.push_back(w > 0 ? w * dlog(w) : 0);
  int contradictions = 0, backtracks = 0, decisions = 0;
  std::vector<int> stack;
  std::vector<std::uint8_t> on_stack(at(N));
  std::vector<std::uint32_t> tmp(at(Wd));
  const auto has = [&](int c, int t) { return (dom[at(c * Wd + (t >> 5))] & (1u << (t & 31))) != 0; };
  const auto propagate = [&]() {
    while (!stack.empty()) {
      const int c = stack.back();
      stack.pop_back();
      on_stack[at(c)] = 0;
      const int x = c % W, y = (c - x) / W;
      for (std::size_t d = 0; d < 4; ++d) {
        const int nx = x + DX[d], ny = y + DY[d];
        if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
        const int n = ny * W + nx;
        std::fill(tmp.begin(), tmp.end(), 0u);
        for (int wd = 0; wd < Wd; ++wd) {
          std::uint32_t bits = dom[at(c * Wd + wd)];
          while (bits) {
            const int t = (wd << 5) + std::countr_zero(bits);
            bits &= bits - 1;
            const std::vector<std::uint32_t>& al = model.allowed[d][at(t)];
            for (int q = 0; q < Wd; ++q) tmp[at(q)] |= al[at(q)];
          }
        }
        bool changed = false, any = false;
        for (int q = 0; q < Wd; ++q) {
          const std::uint32_t o = dom[at(n * Wd + q)], v = o & tmp[at(q)];
          if (v != o) {
            dom[at(n * Wd + q)] = v;
            changed = true;
          }
          if (v) any = true;
        }
        if (!any) return false;
        if (changed && !on_stack[at(n)]) {
          on_stack[at(n)] = 1;
          stack.push_back(n);
        }
      }
    }
    return true;
  };
  const auto clear_stack = [&] {
    while (!stack.empty()) {
      on_stack[at(stack.back())] = 0;
      stack.pop_back();
    }
  };
  if (opts.constrain) {
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const std::optional<std::vector<int>> allow = opts.constrain(x, y);
        if (!allow) continue;
        const int c = y * W + x;
        std::vector<std::uint32_t> bits(at(Wd));
        for (const int t : *allow) set_bit(bits, t);
        for (int q = 0; q < Wd; ++q) dom[at(c * Wd + q)] &= bits[at(q)];
        on_stack[at(c)] = 1;
        stack.push_back(c);
      }
  }
  const auto finish = [&](bool ok, const char* reason) {
    WfcResult r;
    r.ok = ok;
    r.grid.assign(at(N), -1);
    for (int c = 0; c < N; ++c) {
      int best = -1;
      double bw = -1;
      for (int t = 0; t < T; ++t)
        if (has(c, t) && weights[at(t)] > bw) {
          bw = weights[at(t)];
          best = t;
        }
      r.grid[at(c)] = best;
    }
    r.contradictions = contradictions;
    r.backtracks = backtracks;
    r.decisions = decisions;
    r.reason = reason;
    return r;
  };
  for (int c = 0; c < N; ++c)
    if (!on_stack[at(c)]) {
      on_stack[at(c)] = 1;
      stack.push_back(c);
    }
  if (!propagate()) return finish(false, "impossible");
  struct Snap {
    std::vector<std::uint32_t> dom;
    int cell, tile;
  };
  std::deque<Snap> snaps;
  for (;;) {
    if (decisions + backtracks >= steps) return finish(false, "steps");
    int best = -1;
    double best_e = std::numeric_limits<double>::infinity();
    for (int c = 0; c < N; ++c) {
      int n = 0;
      for (int q = 0; q < Wd; ++q) n += std::popcount(dom[at(c * Wd + q)]);
      if (n <= 1) continue;
      double sw = 0, swl = 0;
      for (int q = 0; q < Wd; ++q) {
        std::uint32_t bits = dom[at(c * Wd + q)];
        while (bits) {
          const int t = (q << 5) + std::countr_zero(bits);
          bits &= bits - 1;
          sw += weights[at(t)];
          swl += log_w[at(t)];
        }
      }
      const double e = dlog(sw) - swl / sw + hash2(c, decisions, seed) * 1e-6;
      if (e < best_e) {
        best_e = e;
        best = c;
      }
    }
    if (best < 0) return finish(true, "solved");
    double sw = 0;
    for (int t = 0; t < T; ++t)
      if (has(best, t)) sw += weights[at(t)];
    double r = f.f() * sw;
    int pick = -1;
    for (int t = 0; t < T; ++t)
      if (has(best, t)) {
        pick = t;
        r -= weights[at(t)];
        if (r < 0) break;
      }
    snaps.push_back({dom, best, pick});
    if (static_cast<int>(snaps.size()) > depth_cap) snaps.pop_front();
    decisions += 1;
    for (int q = 0; q < Wd; ++q) dom[at(best * Wd + q)] = 0;
    dom[at(best * Wd + (pick >> 5))] = 1u << (pick & 31);
    on_stack[at(best)] = 1;
    stack.push_back(best);
    bool ok = propagate();
    while (!ok) {
      contradictions += 1;
      clear_stack();
      if (snaps.empty()) return finish(false, "impossible");
      Snap s = std::move(snaps.back());
      snaps.pop_back();
      backtracks += 1;
      dom = std::move(s.dom);
      if (backtracks > max_back) return finish(false, "backtracks");
      dom[at(s.cell * Wd + (s.tile >> 5))] &= ~(1u << (s.tile & 31));
      int left = 0;
      for (int q = 0; q < Wd; ++q) left += std::popcount(dom[at(s.cell * Wd + q)]);
      if (!left) continue;
      on_stack[at(s.cell)] = 1;
      stack.push_back(s.cell);
      ok = propagate();
    }
  }
}

const std::vector<WfcTile>& dungeon_tiles() {
  static const std::vector<WfcTile> list = [] {
    const std::vector<WfcPattern> p{
        {"solid", {"###", "###", "###"}, 7, false}, {"room", {"...", "...", "..."}, 4, false}, {"corridor", {"#.#", "#.#", "#.#"}, 3, true}, {"corner", {"#.#", "#..", "###"}, 2, true},
        {"tee", {"#.#", "...", "###"}, 0.8, true}, {"cross", {"#.#", "...", "#.#"}, 0.4, false}, {"end", {"#.#", "#.#", "###"}, 0.25, true}, {"wall-side", {"###", "...", "..."}, 2, true},
        {"wall-corner", {"###", "#..", "#.."}, 1.6, true}, {"doorway", {"#.#", "...", "..."}, 0.9, true}, {"pillar", {"...", ".#.", "..."}, 0.25, false}};
    return edge_tiles(p);
  }();
  return list;
}

const std::vector<WfcTile>& town_tiles() {
  static const std::vector<WfcTile> list = [] {
    const std::vector<WfcPattern> p{
        {"grass", {"ggg", "ggg", "ggg"}, 5, false}, {"road", {"grg", "grg", "grg"}, 3, true}, {"bend", {"grg", "grr", "ggg"}, 1.4, true}, {"tee", {"grg", "rrr", "ggg"}, 1.2, true},
        {"cross", {"grg", "rrr", "grg"}, 0.6, false}, {"lot", {"ggg", "ghg", "grg"}, 2.2, true}, {"garden", {"ggg", "gfg", "ggg"}, 0.8, false}};
    return edge_tiles(p);
  }();
  return list;
}

std::vector<std::uint8_t> wfc_dungeon_cells(std::string_view seed, int w, int d, std::optional<int> steps) {
  const std::vector<WfcTile>& tiles = dungeon_tiles();
  const WfcModel model = tiled_model(tiles);
  const int gw = std::max(2, w / 3), gh = std::max(2, d / 3);
  const auto solid = [](const std::string& edge) { return edge.find('.') == std::string::npos; };
  WfcOptions o;
  o.width = gw;
  o.height = gh;
  o.seed = seed_of(seed, "wfc-dungeon");
  o.steps = steps;
  o.constrain = [&](int x, int y) -> std::optional<std::vector<int>> {
    if (x > 0 && y > 0 && x < gw - 1 && y < gh - 1) return std::nullopt;
    std::vector<int> out;
    for (std::size_t i = 0; i < tiles.size(); ++i) {
      const auto& e = tiles[i].edges;
      if ((y > 0 || solid(e[0])) && (x < gw - 1 || solid(e[1])) && (y < gh - 1 || solid(e[2])) && (x > 0 || solid(e[3]))) out.push_back(static_cast<int>(i));
    }
    return out;
  };
  const WfcResult res = solve_wfc(model, o);
  std::vector<std::uint8_t> cells(at(w * d));
  for (int gy = 0; gy < gh; ++gy)
    for (int gx = 0; gx < gw; ++gx) {
      const int t = res.grid[at(gy * gw + gx)];
      if (t < 0) continue;
      const std::vector<std::string>& rows = tiles[at(t)].rows;
      for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x) {
          const int cx = gx * 3 + x, cy = gy * 3 + y;
          if (cx < w && cy < d) cells[at(cy * w + cx)] = rows[at(y)][at(x)] == '.' ? 1 : 0;
        }
    }
  for (int i = 0; i < w; ++i) {
    cells[at(i)] = 0;
    cells[at((d - 1) * w + i)] = 0;
  }
  for (int j = 0; j < d; ++j) {
    cells[at(j * w)] = 0;
    cells[at(j * w + w - 1)] = 0;
  }
  return cells;
}

WfcTown wfc_town(std::string_view seed, int w, int d, std::optional<int> steps) {
  const std::vector<WfcTile>& tiles = town_tiles();
  const WfcModel model = tiled_model(tiles);
  const int gw = std::max(2, w / 3), gh = std::max(2, d / 3);
  const auto quiet = [](const std::string& edge) { return edge.find('r') == std::string::npos; };
  WfcOptions o;
  o.width = gw;
  o.height = gh;
  o.seed = seed_of(seed, "wfc-town");
  o.steps = steps;
  o.constrain = [&](int x, int y) -> std::optional<std::vector<int>> {
    if (x > 0 && y > 0 && x < gw - 1 && y < gh - 1) return std::nullopt;
    std::vector<int> out;
    for (std::size_t i = 0; i < tiles.size(); ++i) {
      const auto& e = tiles[i].edges;
      if ((y > 0 || quiet(e[0]) || x == gw >> 1) && (x < gw - 1 || quiet(e[1])) && (y < gh - 1 || quiet(e[2])) && (x > 0 || quiet(e[3]) || y == gh >> 1)) out.push_back(static_cast<int>(i));
    }
    return out;
  };
  WfcTown town;
  town.result = solve_wfc(model, o);
  town.plan.assign(at(d), std::string(at(w), 'g'));
  for (int gy = 0; gy < gh; ++gy)
    for (int gx = 0; gx < gw; ++gx) {
      const int t = town.result.grid[at(gy * gw + gx)];
      if (t < 0) continue;
      for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x) {
          const int cy = gy * 3 + y, cx = gx * 3 + x;
          if (cy < d && cx < w) town.plan[at(cy)][at(cx)] = tiles[at(t)].rows[at(y)][at(x)];
        }
    }
  return town;
}

}  // namespace keel::worldgen
