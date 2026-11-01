// packages/city/src/blocks.ts, districts.ts, landmarks.ts, city.ts. A block's lots read only the plan, never another block, so
// lots_of_block alone is the same bits as that block in the whole city.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>

#include "keel/city.hpp"
#include "keel/hash.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

constexpr double kMargin = 0.6, kKerbLook = 8, kKerbCell = 8;
constexpr int kRun = 4;

struct KerbAt {
  int edge = 0;
  double d = 0, half = 0;
};

/** The road a point is on or beside, as the road field would say it, through a fine bucket grid of the segments. */
class KerbIndex {
 public:
  explicit KerbIndex(const RoadGraph& g) : g_(g) {
    for (const RoadEdge& e : g.edges) {
      const Path& p = *e.path;
      const int L = p.length, segs = p.closed ? L : L - 1;
      const double r = e.half + kKerbLook;
      for (int i0 = 0; i0 < segs; i0 += kRun) {
        double x0 = kInf, z0 = kInf, x1 = -kInf, z1 = -kInf;
        for (int i = i0; i <= std::min(segs, i0 + kRun); ++i) {
          const std::size_t k = idx(i % L);
          x0 = js::min(x0, p.x[k]);
          x1 = js::max(x1, p.x[k]);
          z0 = js::min(z0, p.z[k]);
          z1 = js::max(z1, p.z[k]);
        }
        const auto top_z = static_cast<long long>(std::floor((z1 + r) / kKerbCell)), top_x = static_cast<long long>(std::floor((x1 + r) / kKerbCell));
        for (auto cz = static_cast<long long>(std::floor((z0 - r) / kKerbCell)); cz <= top_z; ++cz) {
          for (auto cx = static_cast<long long>(std::floor((x0 - r) / kKerbCell)); cx <= top_x; ++cx) {
            auto& list = cells_[key(cx, cz)];
            list.push_back(e.id);
            list.push_back(i0);
          }
        }
      }
    }
  }
  std::optional<KerbAt> at(double x, double z) const {
    const auto it = cells_.find(key(static_cast<long long>(std::floor(x / kKerbCell)), static_cast<long long>(std::floor(z / kKerbCell))));
    if (it == cells_.end()) return std::nullopt;
    double bd = kInf, bc = 0;
    int be = -1, bi = 0;
    const std::vector<int>& list = it->second;
    for (std::size_t n = 0; n < list.size(); n += 2) {
      const RoadEdge& e = g_.edges[idx(list[n])];
      const Path& p = *e.path;
      const int segs = p.closed ? p.length : p.length - 1, i0 = list[n + 1];
      for (int i = i0; i < std::min(segs, i0 + kRun); ++i) {
        const int j = (i + 1) % p.length;
        const double ax = p.x[idx(i)], az = p.z[idx(i)], ex = p.x[idx(j)] - ax, ez = p.z[idx(j)] - az, e2 = or_one(ex * ex + ez * ez);
        const double t = js::max(0, js::min(1, ((x - ax) * ex + (z - az) * ez) / e2));
        const double qx = x - (ax + ex * t), qz = z - (az + ez * t), c = std::sqrt(qx * qx + qz * qz), dist = c - e.half;
        if (dist < bd || (dist == bd && (e.id < be || (e.id == be && i < bi)))) {
          bd = dist;
          be = e.id;
          bi = i;
          bc = c;
        }
      }
    }
    if (be < 0 || bd > kKerbLook) return std::nullopt;
    return KerbAt{be, bc, g_.edges[idx(be)].half};
  }

 private:
  static long long key(long long cx, long long cz) { return (cx + 32768) * 65536 + (cz + 32768); }
  const RoadGraph& g_;
  std::unordered_map<long long, std::vector<int>> cells_;
};

struct LotRule {
  std::array<double, 2> width, storeys;
  LotUse use;
};
constexpr LotRule kLots[] = {
    {{30, 56}, {14, 60}, LotUse::tower}, {{18, 34}, {6, 24}, LotUse::block}, {{10, 17}, {3, 6}, LotUse::block}, {{28, 54}, {1, 4}, LotUse::shop},
    {{36, 64}, {1, 3}, LotUse::shop},    {{22, 40}, {1, 2}, LotUse::shop},   {{15, 24}, {1, 3}, LotUse::shop},
};

std::vector<LotFront> fronts_of(const RoadGraph& g, const KerbIndex& kerb, double cy, double sy, double cx, double cz, double hw, double hd) {
  std::vector<LotFront> out;
  constexpr int faces[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
  for (int face = 0; face < 4; ++face) {
    const int nu = faces[face][0], nv = faces[face][1];
    for (int step = 4; step <= 44; step += 4) {
      const double reach = (nu ? hw : hd) + step, u = nu * reach, v = nv * reach;
      const auto at = kerb.at(cx + u * cy + v * sy, cz - u * sy + v * cy);
      if (at && at->d < at->half) {
        out.push_back({at->edge, face, g.edges[idx(at->edge)].cls});
        break;
      }
    }
  }
  return out;
}

/** What the lots of a plan read: built once per cut, shared by every block of it. */
struct Cutter {
  const CityPlan& plan;
  const RoadGraph& g;
  const RoadField& field;
  KerbIndex kerb;
  Draws D;
  double cy, sy;
  std::set<int> claimed;
  explicit Cutter(const CityPlan& p) : plan(p), g(*p.net->graph), field(*p.net->field), kerb(g), D(p.site.seed, "lots"), cy(dcos(p.site.yaw)), sy(dsin(p.site.yaw)) {
    for (const Landmark& l : p.landmarks) claimed.insert(l.block);
  }
  std::array<double, 2> to_grid(double x, double z) const { return {x * cy - z * sy, x * sy + z * cy}; }
  std::array<double, 2> to_world(double gx, double gz) const { return {gx * cy + gz * sy, -gx * sy + gz * cy}; }
  double reach_at(double x, double z) const {
    const auto at = field.at(x, z);
    return (at ? sidewalk_reach(g.edges[idx(at->edge)].cls, std::fabs(at->half)) : sidewalk_reach(RoadClass::arterial, 7.4)) + kMargin;
  }
  bool overhangs(double cx, double cz, double hw, double hd) const {
    for (int k = 0; k < 16; ++k) {
      const double t = k / 4.0, side = std::floor(t), f = t - side;
      const double u = side == 0 ? -hw + 2 * hw * f : side == 1 ? hw : side == 2 ? hw - 2 * hw * f : -hw;
      const double v = side == 0 ? -hd : side == 1 ? -hd + 2 * hd * f : side == 2 ? hd : hd - 2 * hd * f;
      const auto at = kerb.at(cx + u * cy + v * sy, cz - u * sy + v * cy);
      if (at && at->d < sidewalk_reach(g.edges[idx(at->edge)].cls, at->half) + kMargin - 0.5) return true;
    }
    return false;
  }
  std::vector<Lot> cut(int id) const {
    std::vector<Lot> lots;
    if (id < 0 || idx(id) >= plan.blocks.size() || claimed.count(id)) return lots;
    const Block& block = plan.blocks[idx(id)];
    const auto& q = block.corners;
    const int district = plan.block_district[idx(id)];
    const LotRule& spec = kLots[static_cast<int>(plan.districts[idx(district)].kind)];
    std::vector<std::array<double, 2>> gq;
    for (const auto& c : q) gq.push_back(to_grid(c[0], c[1]));
    const auto side = [&](int a, int b) { return reach_at(q[idx(a)][0] * 0.75 + q[idx(b)][0] * 0.25, q[idx(a)][1] * 0.75 + q[idx(b)][1] * 0.25); };
    const double x0 = js::max(gq[0][0], gq[3][0]) + side(3, 0), x1 = js::min(gq[1][0], gq[2][0]) - side(1, 2);
    const double z0 = js::max(gq[0][1], gq[1][1]) + side(0, 1), z1 = js::min(gq[2][1], gq[3][1]) - side(2, 3);
    if (x1 - x0 < 16 || z1 - z0 < 16) return lots;
    const bool wide = x1 - x0 >= z1 - z0;
    const double run = wide ? x1 - x0 : z1 - z0, depth = wide ? z1 - z0 : x1 - x0;
    const int rows = depth > 70 ? 2 : 1;
    const double w0 = spec.width[0], w1 = spec.width[1];
    std::vector<std::vector<Lot>> made(idx(rows));
    double at = 0;
    int k = 0;
    while (run - at > w0 * 0.7) {
      const double w = js::min(run - at, w0 + (w1 - w0) * D.u("width", id, k));
      for (int r = 0; r < rows; ++r) {
        const double a0 = at + 1, a1 = at + w - 1, b0 = (depth / rows) * r + 1, b1 = (depth / rows) * (r + 1) - 1;
        const double gx0 = wide ? x0 + a0 : x0 + b0, gx1 = wide ? x0 + a1 : x0 + b1, gz0 = wide ? z0 + b0 : z0 + a0, gz1 = wide ? z0 + b1 : z0 + a1;
        const auto c = to_world((gx0 + gx1) / 2, (gz0 + gz1) / 2);
        const double cx = c[0], cz = c[1];
        const double roll = D.u("use", id * 8 + r, k);
        const LotUse use = roll < 0.04 ? LotUse::yard : roll < 0.1 ? LotUse::garage : spec.use;
        const std::array<double, 2> height = use == LotUse::yard ? std::array<double, 2>{0, 0} : use == LotUse::garage ? std::array<double, 2>{1, 3} : spec.storeys;
        const auto front = field.at(cx, cz);
        double hw = (gx1 - gx0) / 2, hd = (gz1 - gz0) / 2;
        while (js::min(hw, hd) > 3 && overhangs(cx, cz, hw, hd)) {
          hw -= 2;
          hd -= 2;
        }
        if (js::min(hw, hd) > 3) {
          Lot lot;
          lot.obb = {cx, cz, hw, hd, plan.site.yaw};
          lot.height = height;
          lot.use = use;
          lot.frontage = front ? front->edge : -1;
          lot.block = id;
          lot.key = std::to_string(id) + ":" + std::to_string(k) + ":" + std::to_string(r);
          lot.district = district;
          lot.fronts = fronts_of(g, kerb, cy, sy, cx, cz, hw, hd);
          made[idx(r)].push_back(std::move(lot));
        }
      }
      at += w;
      k += 1;
    }
    for (std::vector<Lot>& row : made) {
      for (std::size_t n = 0; n < row.size(); ++n) {
        if (n > 0) row[n].left = row[n - 1].key;
        if (n + 1 < row.size()) row[n].right = row[n + 1].key;
      }
    }
    for (std::vector<Lot>& row : made) {
      for (Lot& l : row) lots.push_back(std::move(l));
    }
    return lots;
  }
};

// ---- districts.ts

constexpr DistrictKind kKinds[] = {DistrictKind::core, DistrictKind::midtown, DistrictKind::oldtown, DistrictKind::industrial, DistrictKind::docks, DistrictKind::strip, DistrictKind::suburb};
constexpr double kCharacter[7][2] = {{1, 0.02}, {0.75, 0.06}, {0.55, 0.22}, {0.3, 0.28}, {0.25, 0.3}, {0.2, 0.16}, {0.15, 0.05}};
constexpr double kNeon[] = {322, 290, 192, 45, 150, 12, 262, 175};
double deg(double d) { return (d * kPi) / 180; }

std::vector<std::vector<int>> neighbours(const std::vector<Block>& blocks) {
  std::map<std::pair<int, int>, std::vector<int>> by_cell;
  for (const Block& b : blocks) by_cell[{b.cell[0], b.cell[1]}].push_back(b.id);
  std::vector<std::vector<int>> out;
  constexpr int steps[5][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  for (const Block& b : blocks) {
    std::vector<int> near;
    for (const auto& s : steps) {
      const auto it = by_cell.find({b.cell[0] + s[0], b.cell[1] + s[1]});
      if (it == by_cell.end()) continue;
      for (const int o : it->second) {
        if (o != b.id) near.push_back(o);
      }
    }
    out.push_back(std::move(near));
  }
  return out;
}

// ---- landmarks.ts

constexpr double kFits[] = {1, 0.8, 0.65, 0.5};
int rank_of(RoadClass cls) {
  switch (cls) {
    case RoadClass::highway: return 0;
    case RoadClass::arterial: return 1;
    case RoadClass::street: return 2;
    case RoadClass::alley: return 3;
    default: return 4;
  }
}
struct Box {
  double x, z, hw, hd, yaw;
};
Box box_of(const std::vector<std::array<double, 2>>& corners) {
  double x0 = kInf, x1 = -kInf, z0 = kInf, z1 = -kInf;
  for (const auto& c : corners) {
    x0 = js::min(x0, c[0]);
    x1 = js::max(x1, c[0]);
    z0 = js::min(z0, c[1]);
    z1 = js::max(z1, c[1]);
  }
  const double x = (x0 + x1) / 2, z = (z0 + z1) / 2;
  double longest = 0, yaw = 0;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const auto& a = corners[i];
    const auto& b = corners[(i + 1) % corners.size()];
    const double d = dhypot(b[0] - a[0], b[1] - a[1]);
    if (d > longest) {
      longest = d;
      yaw = datan2(b[0] - a[0], b[1] - a[1]);
    }
  }
  double hw = 0, hd = 0;
  const double fx = dsin(yaw), fz = dcos(yaw), rx = dcos(yaw), rz = -dsin(yaw);
  for (const auto& c : corners) {
    const double dx = c[0] - x, dz = c[1] - z;
    hw = js::max(hw, std::fabs(dx * fx + dz * fz));
    hd = js::max(hd, std::fabs(dx * rx + dz * rz));
  }
  return {x, z, hw, hd, yaw};
}
struct Near {
  double x, z, yaw, d;
};
std::optional<Near> nearest_on(const RoadGraph& g, int edge, double x, double z) {
  const RoadEdge& e = g.edges[idx(edge)];
  const RoadNode& a = g.nodes[idx(e.a)];
  const RoadNode& b = g.nodes[idx(e.b)];
  const double dx = b.x - a.x, dz = b.z - a.z, len2 = or_one(dx * dx + dz * dz);
  const double t = js::max(0, js::min(1, ((x - a.x) * dx + (z - a.z) * dz) / len2));
  const double px = a.x + dx * t, pz = a.z + dz * t;
  return Near{px, pz, datan2(dx, dz), dhypot(x - px, z - pz)};
}

}  // namespace

std::vector<Block> blocks_of(const Network& net) {
  const RoadGraph& g = *net.graph;
  std::map<std::pair<int, int>, int> lattice;
  for (const LatticeNode& l : net.lattice) lattice[{l.i, l.j}] = l.node;
  const auto node = [&](int id) { return std::array<double, 2>{g.nodes[idx(id)].x, g.nodes[idx(id)].z}; };
  std::vector<Block> blocks;
  for (const LatticeCell& c : net.streets) {
    const int i = c.i, j = c.j;
    const int A = lattice.at({i, j}), B = lattice.at({i + 1, j}), C = lattice.at({i + 1, j + 1}), Dn = lattice.at({i, j + 1});
    std::vector<std::vector<std::array<double, 2>>> quads;
    if (!c.street) {
      quads.push_back({node(A), node(B), node(C), node(Dn)});
    } else if (c.street->along == 'j') {
      quads.push_back({node(A), node(c.street->from), node(c.street->to), node(Dn)});
      quads.push_back({node(c.street->from), node(B), node(C), node(c.street->to)});
    } else {
      quads.push_back({node(A), node(B), node(c.street->to), node(c.street->from)});
      quads.push_back({node(c.street->from), node(c.street->to), node(C), node(Dn)});
    }
    for (auto& q : quads) blocks.push_back({static_cast<int>(blocks.size()), std::move(q), {i, j}});
  }
  return blocks;
}

std::array<double, 2> block_centre(const Block& b) {
  double x = 0, z = 0;
  for (const auto& c : b.corners) {
    x += c[0];
    z += c[1];
  }
  const auto n = static_cast<double>(b.corners.size());
  return {x / n, z / n};
}

Districts districts_of(const CitySite& site, const std::vector<Block>& blocks) {
  const Draws D(site.seed, "districts");
  const auto edge = [&](std::initializer_list<EdgeTrait> traits) -> const SiteEdge* {
    for (const SiteEdge& e : site.edges) {
      if (std::find(traits.begin(), traits.end(), e.trait) != traits.end()) return &e;
    }
    return nullptr;
  };
  const SiteEdge* water = edge({EdgeTrait::ocean, EdgeTrait::river});
  const SiteEdge* ocean = edge({EdgeTrait::ocean});
  const SiteEdge* rough = edge({EdgeTrait::river, EdgeTrait::mountain});
  const double industry = rough ? rough->bearing : ocean ? ocean->bearing + kPi : D.u("industry") * kTau;
  const double avenue = D.u("strip") * kTau;
  double reach = 1;
  std::vector<std::array<double, 2>> centres;
  for (const Block& b : blocks) {
    centres.push_back(block_centre(b));
    const auto& c = centres.back();
    reach = js::max(reach, std::sqrt(c[0] * c[0] + c[1] * c[1]));
  }
  const double old = D.u("oldtown") * kTau;
  double old_half = deg(30 + 20 * D.u("oldWidth"));
  const auto in_old = [&](int b) {
    const auto& c = centres[idx(b)];
    const double r = std::sqrt(c[0] * c[0] + c[1] * c[1]) / reach;
    return r > 0.2 && r < 0.78 && apart(datan2(c[0], c[1]), old) < old_half;
  };
  const int count = static_cast<int>(blocks.size());
  const auto olds = [&] {
    int n = 0;
    for (int b = 0; b < count; ++b) n += in_old(b) ? 1 : 0;
    return n;
  };
  while (old_half < deg(100) && olds() < 3) old_half += deg(12);
  std::vector<int> first(idx(count));
  for (int b = 0; b < count; ++b) {
    const auto& c = centres[idx(b)];
    const double r = std::sqrt(c[0] * c[0] + c[1] * c[1]) / reach, at = datan2(c[0], c[1]);
    const double score[7] = {
        r < 0.34 ? 1.25 - r * 2 : 0,
        js::max(0, 1 - std::fabs(r - 0.44) / 0.22),
        in_old(b) ? 1.15 : 0,
        r > 0.5 && apart(at, industry) < deg(50) ? 1.1 : 0,
        water && r > 0.62 && apart(at, water->bearing) < deg(40) ? 1.3 : 0,
        r > 0.64 && js::min(apart(at, avenue), apart(at, avenue + kPi)) < deg(24) ? 1.05 : 0,
        r > 0.66 ? 0.62 + (r - 0.66) * 2 : 0,
    };
    int best = 6;
    double top = -kInf;
    const double noise = D.flat("district", blocks[idx(b)].id) * 0.15;
    for (int k = 0; k < 7; ++k) {
      const double v = score[k] + noise + (score[k] > 0 ? 0 : -9);
      if (v > top) {
        top = v;
        best = k;
      }
    }
    first[idx(b)] = best;
  }
  int middle = 0;
  double near = kInf;
  for (int b = 0; b < count; ++b) {
    const auto& c = centres[idx(b)];
    const double e = c[0] * c[0] + c[1] * c[1];
    if (e < near) {
      near = e;
      middle = blocks[idx(b)].id;
    }
  }
  if (count) first[idx(middle)] = 0;
  const auto nb = neighbours(blocks);
  int total[7] = {};
  for (const int k : first) total[k] += 1;
  std::vector<int> kind(idx(count));
  for (int id = 0; id < count; ++id) {
    const int k = first[idx(id)];
    const bool beside = std::any_of(nb[idx(id)].begin(), nb[idx(id)].end(), [&](int o) { return first[idx(o)] == k; });
    if (id == middle || total[k] == 1 || beside) {
      kind[idx(id)] = k;
      continue;
    }
    int counts[7] = {};
    for (const int o : nb[idx(id)]) counts[first[idx(o)]] += 1;
    int best = k, most = 1;
    for (int kk = 0; kk < 7; ++kk) {
      if (counts[kk] > most) {
        most = counts[kk];
        best = kk;
      }
    }
    if (best != k) {
      total[k] -= 1;
      total[best] += 1;
    }
    kind[idx(id)] = best;
  }
  Districts out;
  out.block_district.assign(idx(count), -1);
  for (const Block& b : blocks) {
    if (out.block_district[idx(b.id)] >= 0) continue;
    const int id = static_cast<int>(out.districts.size()), k = kind[idx(b.id)];
    std::vector<int> members, stack{b.id};
    out.block_district[idx(b.id)] = id;
    while (!stack.empty()) {
      const int n = stack.back();
      stack.pop_back();
      members.push_back(n);
      for (const int o : nb[idx(n)]) {
        if (out.block_district[idx(o)] < 0 && kind[idx(o)] == k) {
          out.block_district[idx(o)] = id;
          stack.push_back(o);
        }
      }
    }
    std::sort(members.begin(), members.end());
    const Draws Dd(site.seed, "district|" + std::to_string(members[0]));
    const double density = kCharacter[k][0], decay = kCharacter[k][1], wealth = Dd.u("wealth");
    const int hue_count = 2 + static_cast<int>(std::floor(Dd.u("hues") * 3)), start = static_cast<int>(std::floor(Dd.u("hue0") * 8));
    const int step = 1 + static_cast<int>(std::floor(Dd.u("hueStep") * 3));
    District d;
    d.id = id;
    d.kind = kKinds[k];
    for (int n = 0; n < hue_count; ++n) d.hues.push_back(kNeon[(start + n * step) % 8]);
    d.density = js::min(1, density * (0.85 + 0.3 * Dd.u("density")));
    d.wealth = wealth;
    d.decay = js::min(0.6, decay * (1.6 - wealth) * (0.6 + 0.8 * Dd.u("decay")));
    d.blocks = std::move(members);
    out.districts.push_back(std::move(d));
  }
  return out;
}

std::vector<Landmark> claim_landmarks(const CitySite& site, const RoadGraph& graph, const std::vector<Block>& blocks, const std::vector<District>& districts, const std::vector<int>& block_district,
                                      std::span<const LandmarkWant> wants) {
  std::vector<Landmark> out;
  if (wants.empty()) return out;
  std::set<int> taken;
  for (const LandmarkWant& want : wants) {
    struct Gated {
      int edge;
      Near near;
    };
    const auto gate_for = [&](double x, double z) -> std::optional<Gated> {
      const int need = rank_of(want.road.value_or(RoadClass::alley));
      std::optional<Gated> best;
      for (const RoadEdge& e : graph.edges) {
        if (rank_of(e.cls) > need) continue;
        const auto near = nearest_on(graph, e.id, x, z);
        if (!near) continue;
        if (!best || near->d < best->near.d) best = Gated{e.id, *near};
      }
      return best;
    };
    std::optional<Landmark> claim;
    for (const double fit : kFits) {
      std::optional<std::pair<double, Landmark>> best;
      for (const Block& block : blocks) {
        if (taken.count(block.id)) continue;
        const DistrictKind kind = districts[idx(block_district[idx(block.id)])].kind;
        if (want.districts && !want.districts->empty() && std::find(want.districts->begin(), want.districts->end(), kind) == want.districts->end()) continue;
        const Box box = box_of(block.corners);
        if (box.hw < want.half_l * fit || box.hd < want.half_d * fit) continue;
        const auto gate = gate_for(box.x, box.z);
        if (!gate) continue;
        if (gate->near.d > box.hw + box.hd) continue;
        const double room = js::min(3, (box.hw * box.hd) / js::max(1, want.half_l * want.half_d));
        const double out2 = dhypot(box.x, box.z) / js::max(1, site.core);
        const double score = room * 240 + js::min(1, out2) * 300 - gate->near.d * 0.6 + fnv1a32(site.seed + ":" + want.kind + ":" + std::to_string(block.id)) % 40;
        if (best && score <= best->first) continue;
        Landmark mark;
        mark.kind = want.kind;
        mark.name = want.name;
        mark.obb = {box.x, box.z, js::min(want.half_l, box.hw), js::min(want.half_d, box.hd), gate->near.yaw};
        mark.block = block.id;
        mark.gate = {gate->edge, gate->near.x, gate->near.z, gate->near.yaw};
        best = std::make_pair(score, std::move(mark));
      }
      if (best) {
        claim = std::move(best->second);
        break;
      }
    }
    if (!claim) continue;
    taken.insert(claim->block);
    out.push_back(std::move(*claim));
  }
  return out;
}

CitySite city_site(std::string_view seed, double size, const std::optional<CellRef>& cell, const CityOptions& options) {
  CitySite site = site_of(seed, size, cell);
  if (options.edges) site.edges = *options.edges;
  return site;
}

CityPlan plan_city(std::string_view seed, double size, const std::optional<CellRef>& cell, std::span<const LandmarkWant> wants, const CityOptions& options) {
  CityPlan plan;
  plan.site = city_site(seed, size, cell, options);
  plan.net = std::make_shared<const Network>(lay_roads(plan.site, options));
  plan.blocks = blocks_of(*plan.net);
  Districts d = districts_of(plan.site, plan.blocks);
  plan.districts = std::move(d.districts);
  plan.block_district = std::move(d.block_district);
  plan.landmarks = claim_landmarks(plan.site, *plan.net->graph, plan.blocks, plan.districts, plan.block_district, wants);
  return plan;
}

std::vector<Lot> lots_of_block(const CityPlan& plan, int block) { return Cutter(plan).cut(block); }

std::optional<Lot> lot_alone(const CityPlan& plan, std::string_view key) {
  const int block = std::stoi(std::string(key.substr(0, key.find(':'))));
  for (Lot& lot : lots_of_block(plan, block)) {
    if (lot.key == key) return std::move(lot);
  }
  return std::nullopt;
}

City city_from_plan(std::shared_ptr<const CityPlan> plan) {
  City city;
  const Cutter cutter(*plan);
  for (const Block& b : plan->blocks) {
    for (Lot& l : cutter.cut(b.id)) city.lots.push_back(std::move(l));
  }
  city.plan = std::move(plan);
  return city;
}

City generate_city(std::string_view seed, double size, const std::optional<CellRef>& cell, std::span<const LandmarkWant> wants, const CityOptions& options) {
  return city_from_plan(std::make_shared<const CityPlan>(plan_city(seed, size, cell, wants, options)));
}

namespace {

std::string number_bits(double v) {
  std::string out(sizeof(double), '\0');
  std::memcpy(out.data(), &v, sizeof(double));
  return out;
}
std::string city_key(std::string_view seed, double size, const std::optional<CellRef>& cell, std::span<const LandmarkWant> wants, const CityOptions& o) {
  std::string k(seed);
  k += '\0';
  k += number_bits(size);
  if (cell) k += "c" + cell->world + '\0' + number_bits(cell->x) + number_bits(cell->z);
  for (const LandmarkWant& w : wants) {
    k += "w" + w.kind + '\0' + w.name + '\0' + number_bits(w.half_l) + number_bits(w.half_d) + (w.road ? std::string(1, static_cast<char>(1 + static_cast<int>(*w.road))) : "0");
    if (w.districts) {
      for (const DistrictKind d : *w.districts) k += static_cast<char>('a' + static_cast<int>(d));
    }
    k += ';';
  }
  if (o.bridges) k += "b" + std::to_string(*o.bridges);
  if (o.edges) {
    k += "e";
    for (const SiteEdge& e : *o.edges) k += static_cast<char>('a' + static_cast<int>(e.trait)) + number_bits(e.bearing);
  }
  if (o.links) {
    k += "l";
    for (const CityLink& l : *o.links) k += number_bits(l.bearing) + (l.bridge ? "1" : "0");
  }
  return k;
}

}  // namespace

std::shared_ptr<const City> shared_city(std::string_view seed, double size, const std::optional<CellRef>& cell, std::span<const LandmarkWant> wants, const CityOptions& options) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const City>> held;
  const std::string key = city_key(seed, size, cell, wants, options);
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[key].lock()) return hit;
  }
  auto made = std::make_shared<const City>(generate_city(seed, size, cell, wants, options));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[key].lock()) return raced;
  held[key] = made;
  return made;
}

std::vector<CityPart> city_parts(const City& city) {
  std::vector<CityPart> out;
  for (const RoadPart& r : road_parts(city.graph())) out.push_back({"road." + r.path, r.kind, "structure", "node[" + std::to_string(r.a) + "],node[" + std::to_string(r.b) + "]", r.id});
  const CityPlan& p = *city.plan;
  for (const District& d : p.districts) out.push_back({"district[" + std::to_string(d.id) + "]", std::string(name_of(d.kind)), "area", "city", kPartDistrict + d.id});
  for (const Block& b : p.blocks) out.push_back({"block[" + std::to_string(b.id) + "]", "block", "area", "district[" + std::to_string(p.block_district[idx(b.id)]) + "]", kPartBlock + b.id});
  for (std::size_t i = 0; i < city.lots.size(); ++i) {
    const Lot& l = city.lots[i];
    out.push_back({"block[" + std::to_string(l.block) + "].lot[" + l.key + "]", std::string(name_of(l.use)), "lot", "block[" + std::to_string(l.block) + "]", kPartLot + static_cast<int>(i)});
  }
  for (std::size_t i = 0; i < p.landmarks.size(); ++i) {
    const Landmark& l = p.landmarks[i];
    out.push_back({"landmark." + l.kind + "[" + std::to_string(i) + "]", l.kind, "landmark", "block[" + std::to_string(l.block) + "]", kPartLandmark + static_cast<int>(i)});
  }
  return out;
}

}  // namespace keel
