// packages/terrain/src/hpa.ts. The heap is the TS's line for line: the order equal priorities come out in is part of a route.
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>

#include "keel/colour.hpp"
#include "keel/js_math.hpp"
#include "keel/terrain_path.hpp"

namespace keel::terrain {
namespace {

constexpr int kOrth = 5, kDiag = 7;
constexpr double kInf = std::numeric_limits<double>::infinity();

class Heap {
 public:
  std::size_t size() const { return p_.size(); }
  void push(double pr, int val) {
    std::size_t i = p_.size();
    p_.push_back(pr);
    v_.push_back(val);
    while (i > 0) {
      const std::size_t up = (i - 1) >> 1;
      if (p_[up] <= pr) break;
      p_[i] = p_[up];
      v_[i] = v_[up];
      i = up;
    }
    p_[i] = pr;
    v_[i] = val;
  }
  std::pair<double, int> pop() {
    const std::pair<double, int> top{p_[0], v_[0]};
    const double lp = p_.back();
    const int lv = v_.back();
    p_.pop_back();
    v_.pop_back();
    if (!p_.empty()) {
      std::size_t i = 0;
      const std::size_t n = p_.size();
      for (;;) {
        const std::size_t l = 2 * i + 1, r = l + 1;
        std::size_t m = i;
        double mp = lp;
        if (l < n && p_[l] < mp) {
          m = l;
          mp = p_[l];
        }
        if (r < n && p_[r] < mp) {
          m = r;
          mp = p_[r];
        }
        if (m == i) break;
        p_[i] = p_[m];
        v_[i] = v_[m];
        i = m;
      }
      p_[i] = lp;
      v_[i] = lv;
    }
    return top;
  }

 private:
  std::vector<double> p_;
  std::vector<int> v_;
};

}  // namespace

SectorGraph::SectorGraph(std::shared_ptr<const PathGrid> grid, int size, int spacing) : g_(std::move(grid)), size_(size), spacing_(spacing), width_(g_->width), depth_(g_->depth) {
  sectors_x_ = static_cast<int>(std::ceil(static_cast<double>(width_) / size_));
  sectors_z_ = static_cast<int>(std::ceil(static_cast<double>(depth_) / size_));
  local_.assign(static_cast<std::size_t>(width_) * static_cast<std::size_t>(depth_), kInf);
  build();
}

int SectorGraph::sector_of(int i, int j) const { return (j / size_) * sectors_x_ + i / size_; }
std::array<int, 4> SectorGraph::sector_rect(int s) const {
  const int si = s % sectors_x_, sj = s / sectors_x_;
  return {si * size_, sj * size_, std::min(width_, (si + 1) * size_), std::min(depth_, (sj + 1) * size_)};
}

void SectorGraph::search(int start, const std::array<int, 4>& rect, bool backward) {
  for (const int k : touched_) local_[static_cast<std::size_t>(k)] = kInf;
  touched_.clear();
  const auto [i0, j0, i1, j1] = rect;
  Heap heap;
  local_[static_cast<std::size_t>(start)] = 0;
  touched_.push_back(start);
  heap.push(0, start);
  while (heap.size()) {
    const auto [dk, k] = heap.pop();
    if (dk > local_[static_cast<std::size_t>(k)]) continue;
    const int i = k % width_, j = (k - i) / width_;
    const int lk = g_->links[static_cast<std::size_t>(k)];
    for (std::size_t d = 0; d < 8; d += 1) {
      if (!(lk & (1 << d))) continue;
      const int ni = i + kDx8[d], nj = j + kDz8[d];
      if (ni < i0 || nj < j0 || ni >= i1 || nj >= j1) continue;
      const int nk = nj * width_ + ni;
      const double step = (d & 1 ? kDiag : kOrth) * static_cast<double>(backward ? g_->cost[static_cast<std::size_t>(k)] : g_->cost[static_cast<std::size_t>(nk)]);
      const double nd = dk + step;
      double& at = local_[static_cast<std::size_t>(nk)];
      if (nd < at) {
        if (at == kInf) touched_.push_back(nk);
        at = nd;
        heap.push(nd, nk);
      }
    }
  }
}

void SectorGraph::build() {
  nodes_.clear();
  edges_.clear();
  by_sector_.assign(static_cast<std::size_t>(sectors_x_ * sectors_z_), {});
  const int W = width_, D = depth_;
  const auto add = [&](int k) {
    const int s = sector_of(k % W, k / W), id = static_cast<int>(nodes_.size());
    nodes_.push_back({k, s});
    edges_.emplace_back();
    by_sector_[static_cast<std::size_t>(s)].push_back(id);
    return id;
  };
  const auto link = [&](int a, int b) {
    const auto ka = static_cast<std::size_t>(nodes_[static_cast<std::size_t>(a)].k), kb = static_cast<std::size_t>(nodes_[static_cast<std::size_t>(b)].k);
    edges_[static_cast<std::size_t>(a)].emplace_back(b, kOrth * static_cast<double>(g_->cost[kb]));
    edges_[static_cast<std::size_t>(b)].emplace_back(a, kOrth * static_cast<double>(g_->cost[ka]));
  };
  // Portals: runs of orthogonal crossings along each border.
  using Crossing = std::function<std::optional<std::pair<int, int>>(int)>;
  const auto runs = [&](int len, const Crossing& crossing) {
    int start = -1;
    for (int s = 0; s <= len; s += 1) {
      const auto c = s < len ? crossing(s) : std::nullopt;
      if (c && start < 0) start = s;
      if (!c && start >= 0) {
        const int end = s - 1;
        // (A short run gets a portal in its middle; a long one, one at each end and every `spacing` between.)
        std::vector<int> at;
        if (end - start < spacing_) at.push_back((start + end) >> 1);
        else {
          const int n = static_cast<int>(std::ceil(static_cast<double>(end - start) / spacing_));
          for (int q = 0; q <= n; q += 1) at.push_back(static_cast<int>(js_round(start + (static_cast<double>(end - start) * q) / n)));
        }
        for (const int p : at) {
          const auto [a, b] = *crossing(p);
          const int na = add(a), nb = add(b);
          link(na, nb);
        }
        start = -1;
      }
    }
  };
  for (int sj = 0; sj < sectors_z_; sj += 1)
    for (int si = 0; si < sectors_x_; si += 1) {
      const auto [i0, j0, i1, j1] = sector_rect(sj * sectors_x_ + si);
      if (i1 < W) runs(j1 - j0, [&, i1 = i1, j0 = j0](int s) -> std::optional<std::pair<int, int>> {
        const int k = (j0 + s) * W + i1 - 1;
        if (g_->links[static_cast<std::size_t>(k)] & (1 << 2)) return std::pair{k, k + 1};
        return std::nullopt;
      });
      if (j1 < D) runs(i1 - i0, [&, i0 = i0, j1 = j1](int s) -> std::optional<std::pair<int, int>> {
        const int k = (j1 - 1) * W + i0 + s;
        if (g_->links[static_cast<std::size_t>(k)] & 1) return std::pair{k, k + W};
        return std::nullopt;
      });
    }
  // Inside each sector: every node to every other it can walk to.
  int count = 0;
  for (std::size_t s = 0; s < by_sector_.size(); s += 1) {
    const auto& list = by_sector_[s];
    if (list.size() < 2) continue;
    const auto rect = sector_rect(static_cast<int>(s));
    for (const int a : list) {
      search(nodes_[static_cast<std::size_t>(a)].k, rect, false);
      for (const int b : list) {
        const double at = local_[static_cast<std::size_t>(nodes_[static_cast<std::size_t>(b)].k)];
        if (b != a && at != kInf) {
          edges_[static_cast<std::size_t>(a)].emplace_back(b, at);
          count += 1;
        }
      }
    }
  }
  stats_ = {static_cast<int>(nodes_.size()), count + static_cast<int>(nodes_.size())};
}

std::optional<SectorRoute> SectorGraph::route(std::array<int, 2> from, std::array<int, 2> to) {
  const int W = width_;
  const int s = from[1] * W + from[0], e = to[1] * W + to[0];
  if (!g_->cost[static_cast<std::size_t>(s)] || !g_->cost[static_cast<std::size_t>(e)]) return std::nullopt;
  const auto node_k = [&](int a) { return nodes_[static_cast<std::size_t>(a)].k; };
  const auto octile = [&](int a, int b) {
    const int ai = a % W, aj = (a - ai) / W, bi = b % W, bj = (b - bi) / W;
    const int dx = std::abs(ai - bi), dz = std::abs(aj - bj);
    return static_cast<double>(kOrth * std::max(dx, dz) + (kDiag - kOrth) * std::min(dx, dz));
  };
  const int ss = sector_of(from[0], from[1]), es = sector_of(to[0], to[1]);
  // The start's costs to its sector's nodes; each end-sector node's cost to the goal.
  search(s, sector_rect(ss), false);
  std::vector<std::pair<int, double>> start_to;
  for (const int a : by_sector_[static_cast<std::size_t>(ss)]) {
    const double at = local_[static_cast<std::size_t>(node_k(a))];
    if (at != kInf) start_to.emplace_back(a, at);
  }
  const double direct = ss == es && local_[static_cast<std::size_t>(e)] != kInf ? local_[static_cast<std::size_t>(e)] : kInf;
  search(e, sector_rect(es), true);
  std::unordered_map<int, double> to_goal;
  for (const int b : by_sector_[static_cast<std::size_t>(es)]) {
    const double at = local_[static_cast<std::size_t>(node_k(b))];
    if (at != kInf) to_goal[b] = at;
  }
  // A* over the nodes.
  std::vector<double> G(nodes_.size(), kInf);
  std::vector<int> came(nodes_.size(), -2);
  Heap heap;
  for (const auto& [a, c] : start_to) {
    G[static_cast<std::size_t>(a)] = c;
    came[static_cast<std::size_t>(a)] = -2;
    heap.push(c + octile(node_k(a), e), a);
  }
  double best = direct;
  int best_via = -2;
  while (heap.size()) {
    const auto [f, a] = heap.pop();
    if (f >= best) break;
    const double ga = G[static_cast<std::size_t>(a)];
    if (f - octile(node_k(a), e) > ga + 1e-9) continue;
    const auto tg = to_goal.find(a);
    if (tg != to_goal.end() && ga + tg->second < best) {
      best = ga + tg->second;
      best_via = a;
    }
    for (const auto& [b, c] : edges_[static_cast<std::size_t>(a)]) {
      const double nb = ga + c;
      if (nb < G[static_cast<std::size_t>(b)]) {
        G[static_cast<std::size_t>(b)] = nb;
        came[static_cast<std::size_t>(b)] = a;
        heap.push(nb + octile(node_k(b), e), b);
      }
    }
  }
  if (best == kInf) return std::nullopt;
  SectorRoute out;
  out.cost = best;
  for (int a = best_via; a >= 0; a = came[static_cast<std::size_t>(a)]) out.nodes.push_back(a);
  std::reverse(out.nodes.begin(), out.nodes.end());
  out.sectors.push_back(ss);
  for (const int a : out.nodes) {
    const int sc = nodes_[static_cast<std::size_t>(a)].sector;
    if (out.sectors.back() != sc) out.sectors.push_back(sc);
  }
  if (out.sectors.back() != es) out.sectors.push_back(es);
  return out;
}

std::vector<std::uint8_t> SectorGraph::corridor(const SectorRoute& route, int pad) const {
  std::vector<std::uint8_t> mask(static_cast<std::size_t>(width_) * static_cast<std::size_t>(depth_));
  for (const int s : route.sectors) {
    const int si = s % sectors_x_, sj = s / sectors_x_;
    for (int dj = -pad; dj <= pad; dj += 1)
      for (int di = -pad; di <= pad; di += 1) {
        const int a = si + di, b = sj + dj;
        if (a < 0 || b < 0 || a >= sectors_x_ || b >= sectors_z_) continue;
        const auto [i0, j0, i1, j1] = sector_rect(b * sectors_x_ + a);
        for (int j = j0; j < j1; j += 1) std::fill(mask.begin() + j * width_ + i0, mask.begin() + j * width_ + i1, std::uint8_t{1});
      }
  }
  return mask;
}

void SectorGraph::refresh(std::shared_ptr<const PathGrid> next) {
  if (next) {
    if (next->width != width_ || next->depth != depth_) throw std::range_error("refresh takes a grid of the same size.");
    g_ = std::move(next);
  }
  build();
}

}  // namespace keel::terrain
