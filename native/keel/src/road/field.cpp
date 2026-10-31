// packages/road/src/field.ts. The scratch workspace isn't ported: it reuses a buffer between windows and changes no output.
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/plain.hpp"
#include "keel/road.hpp"

namespace keel {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
double or_one(double x) { return x == 0 || std::isnan(x) ? 1 : x; }
std::size_t idx(int i) { return static_cast<std::size_t>(i); }
long long cell(double v) { return static_cast<long long>(std::floor(v / kRoadChunk)); }

struct Junction {
  double x, z, r2;
};
std::vector<Junction> junctions_of(const RoadGraph& g) {
  std::vector<Junction> out;
  for (std::size_t i = 0; i < g.nodes.size(); ++i) {
    const std::vector<int>& es = g.at[i];
    int ends = 0;
    for (const int id : es) ends += g.edges[idx(id)].a == g.edges[idx(id)].b ? 0 : 1;
    const bool mixed = ends == 2 && es.size() >= 2 ? g.edges[idx(es[0])].cls != g.edges[idx(es[1])].cls : ends == 2;
    if (ends < 3 && !mixed) continue;
    double r = -kInf;
    for (const int id : es) r = js::max(r, g.edges[idx(id)].half);
    r += 1.5;
    out.push_back({g.nodes[i].x, g.nodes[i].z, r * r});
  }
  return out;
}

}  // namespace

RoadField::RoadField(std::shared_ptr<const RoadGraph> graph) : graph_(std::move(graph)) {
  for (const RoadEdge& e : graph_->edges) {
    const Path& p = *e.path;
    const int L = p.length, count = p.closed ? L : L - 1;
    for (int i = 0; i < count; ++i) {
      const int j = (i + 1) % L;
      const double r = kRoadReach + e.half;
      const double xi = p.x[idx(i)], xj = p.x[idx(j)], zi = p.z[idx(i)], zj = p.z[idx(j)];
      const long long cx0 = cell(js::min(xi, xj) - r), cx1 = cell(js::max(xi, xj) + r), cz0 = cell(js::min(zi, zj) - r), cz1 = cell(js::max(zi, zj) + r);
      for (long long cz = cz0; cz <= cz1; ++cz) {
        for (long long cx = cx0; cx <= cx1; ++cx) {
          std::vector<int>& list = segs_[{cx, cz}];
          list.push_back(e.id);
          list.push_back(i);
        }
      }
    }
  }
  for (const Junction& j : junctions_of(*graph_)) {
    const double r = std::sqrt(j.r2);
    for (long long cz = cell(j.z - r); cz <= cell(j.z + r); ++cz) {
      for (long long cx = cell(j.x - r); cx <= cell(j.x + r); ++cx) near_[{cx, cz}].push_back({j.x, j.z, j.r2});
    }
  }
}

bool RoadField::in_junction(double x, double z) const {
  const auto it = near_.find({cell(x), cell(z)});
  if (it == near_.end()) return false;
  for (const Round& j : it->second) {
    if ((x - j.x) * (x - j.x) + (z - j.z) * (z - j.z) < j.r2) return true;
  }
  return false;
}

RoadField::Nearest RoadField::nearest(const std::vector<int>& list, double px, double pz) const {
  Nearest b{kInf, -1, 0, 0};
  for (std::size_t n = 0; n + 1 < list.size(); n += 2) {
    const RoadEdge& e = graph_->edges[idx(list[n])];
    const int i = list[n + 1];
    const Path& p = *e.path;
    const int j = (i + 1) % p.length;
    const double ax = p.x[idx(i)], az = p.z[idx(i)], ex = p.x[idx(j)] - ax, ez = p.z[idx(j)] - az, e2 = or_one(ex * ex + ez * ez);
    const double t = js::max(0.0, js::min(1.0, ((px - ax) * ex + (pz - az) * ez) / e2));
    const double qx = px - (ax + ex * t), qz = pz - (az + ez * t), dist = std::sqrt(qx * qx + qz * qz) - e.half;
    if (dist < b.dist || (dist == b.dist && (e.id < b.edge || (e.id == b.edge && i < b.sample)))) b = {dist, e.id, i, t};
  }
  return b;
}

RoadAt RoadField::describe(double px, double pz, int e, int i, double t) const {
  const RoadEdge& edge = graph_->edges[idx(e)];
  const Path& p = *edge.path;
  const int j = (i + 1) % p.length;
  const double ax = p.x[idx(i)], az = p.z[idx(i)], ex = p.x[idx(j)] - ax, ez = p.z[idx(j)] - az, len = or_one(std::sqrt(ex * ex + ez * ez));
  const double qx = px - (ax + ex * t), qz = pz - (az + ez * t);
  const double side = (qx * ez - qz * ex) / len >= 0 ? 1 : -1;
  return {e, std::sqrt(qx * qx + qz * qz) * side, i + t, edge.half, p.curve[idx(i)], in_junction(px, pz)};
}

std::shared_ptr<const FieldChunk> RoadField::chunk(int cx, int cz) {
  const Key key{cx, cz};
  if (const auto it = chunks_.find(key); it != chunks_.end()) return it->second;
  const int n = kRoadChunkTexels;
  auto c = std::make_shared<FieldChunk>();
  c->cx = cx;
  c->cz = cz;
  c->data.assign(idx(n * n * 4), 0.f);
  c->edge.assign(idx(n * n), -1);
  const auto found = segs_.find(key);
  for (int v = 0; v < n; ++v) {
    for (int u = 0; u < n; ++u) {
      const std::size_t k = idx(v * n + u);
      const double px = static_cast<double>(cx) * kRoadChunk + (u + 0.5) / kRoadTpm, pz = static_cast<double>(cz) * kRoadChunk + (v + 0.5) / kRoadTpm;
      c->data[k * 4] = static_cast<float>(kRoadFar);
      if (found == segs_.end()) continue;
      const Nearest b = nearest(found->second, px, pz);
      if (b.edge < 0 || b.dist > kRoadReach) continue;
      const RoadAt r = describe(px, pz, b.edge, b.sample, b.t);
      c->data[k * 4] = static_cast<float>(r.d);
      c->data[k * 4 + 1] = static_cast<float>(r.junction ? -r.half : r.half);
      c->data[k * 4 + 2] = static_cast<float>(r.s);
      c->data[k * 4 + 3] = static_cast<float>(r.curve);
      c->edge[k] = b.edge;
    }
  }
  chunks_[key] = c;
  return c;
}

std::optional<RoadAt> RoadField::at(double x, double z) const {
  const auto found = segs_.find({cell(x), cell(z)});
  if (found == segs_.end()) return std::nullopt;
  const Nearest b = nearest(found->second, x, z);
  if (b.edge < 0 || b.dist > kRoadReach) return std::nullopt;
  return describe(x, z, b.edge, b.sample, b.t);
}

FieldWindowSteps::FieldWindowSteps(std::shared_ptr<const RoadGraph> graph, double x0, double z0, int width, int height, double tpm, double reach) : graph_(std::move(graph)), reach_(reach) {
  const auto n = idx(width * height);
  out_.x0 = x0;
  out_.z0 = z0;
  out_.width = width;
  out_.height = height;
  out_.tpm = tpm;
  out_.data.assign(n * 4, 0.f);
  out_.edge.assign(n, -1);
  best_.assign(n, kInf);
  seen_.assign(n, -1);
  for (std::size_t k = 0; k < n; ++k) out_.data[k * 4] = static_cast<float>(kRoadFar);
}

double FieldWindowSteps::progress() const { return graph_->edges.empty() ? 1 : static_cast<double>(road_) / static_cast<double>(graph_->edges.size()); }

bool FieldWindowSteps::step() {
  if (road_ >= graph_->edges.size()) return false;
  const RoadEdge& e = graph_->edges[road_++];
  const Path& p = *e.path;
  const int L = p.length, count = p.closed ? L : L - 1;
  const double r = reach_ + e.half, x0 = out_.x0, z0 = out_.z0, tpm = out_.tpm;
  const int width = out_.width, height = out_.height;
  const auto turn_at = [&](int i) {
    if (!p.closed && (i <= 0 || i >= L - 1)) return kInf;
    const std::size_t a = idx((i - 1 + L) % L), b = idx(i % L), c = idx((i + 1) % L);
    const double ux = p.x[b] - p.x[a], uz = p.z[b] - p.z[a], vx = p.x[c] - p.x[b], vz = p.z[c] - p.z[b];
    const double lu = or_one(dhypot(ux, uz)), lv = or_one(dhypot(vx, vz));
    return dacos(js::max(-1.0, js::min(1.0, (ux * vx + uz * vz) / (lu * lv))));
  };
  for (int i = 0; i < count; ++i) {
    const int j = (i + 1) % L;
    const double ax = p.x[idx(i)], az = p.z[idx(i)], ex = p.x[idx(j)] - ax, ez = p.z[idx(j)] - az;
    const double margin = 2 * r + 3 + 3 / tpm;
    if (js::max(ax, ax + ex) + margin < x0 || js::min(ax, ax + ex) - margin > x0 + width / tpm || js::max(az, az + ez) + margin < z0 || js::min(az, az + ez) - margin > z0 + height / tpm) continue;
    const double e2 = or_one(ex * ex + ez * ez), len = std::sqrt(e2);
    const double dx = ex / len, dz = ez / len, nx = -dz, nz = dx;
    const double back = js::min(r + 2, r * js::min(2.0, turn_at(i)) + 2), ahead = js::min(r + 2, r * js::min(2.0, turn_at(j)) + 2);
    ++stamp_;
    const double step = 0.5 / tpm, span = r + 1.5 / tpm;
    for (double a = -back; a <= len + ahead; a += step) {
      for (double b = -span; b <= span; b += step) {
        const double fu = std::floor((ax + dx * a + nx * b - x0) * tpm), fv = std::floor((az + dz * a + nz * b - z0) * tpm);
        if (fu < 0 || fv < 0 || fu >= width || fv >= height) continue;
        const int u = static_cast<int>(fu), v = static_cast<int>(fv);
        const std::size_t k = idx(v * width + u);
        if (seen_[k] == stamp_) continue;
        seen_[k] = stamp_;
        const double px = x0 + (u + 0.5) / tpm, pz = z0 + (v + 0.5) / tpm;
        const double t = js::max(0.0, js::min(1.0, ((px - ax) * ex + (pz - az) * ez) / e2));
        const double qx = px - (ax + ex * t), qz = pz - (az + ez * t), dist = std::sqrt(qx * qx + qz * qz), from_edge = dist - e.half;
        if (from_edge > reach_) continue;
        const int prev = out_.edge[k];
        if (from_edge > best_[k] || (from_edge == best_[k] && prev >= 0 && prev < e.id)) continue;
        best_[k] = from_edge;
        out_.edge[k] = e.id;
        const double side = (qx * ez - qz * ex) / len >= 0 ? 1 : -1;
        out_.data[k * 4] = static_cast<float>(dist * side);
        out_.data[k * 4 + 1] = static_cast<float>(e.half);
        out_.data[k * 4 + 2] = static_cast<float>(i + t);
        out_.data[k * 4 + 3] = static_cast<float>(p.curve[idx(i)]);
      }
    }
  }
  return true;
}

FieldWindow FieldWindowSteps::finish() {
  while (step()) {
  }
  const double x0 = out_.x0, z0 = out_.z0, tpm = out_.tpm;
  const int width = out_.width, height = out_.height;
  for (const Junction& q : junctions_of(*graph_)) {
    const double r = std::sqrt(q.r2);
    const int u0 = static_cast<int>(js::max(0.0, std::floor((q.x - r - x0) * tpm))), u1 = static_cast<int>(js::min(width - 1.0, std::ceil((q.x + r - x0) * tpm)));
    const int v0 = static_cast<int>(js::max(0.0, std::floor((q.z - r - z0) * tpm))), v1 = static_cast<int>(js::min(height - 1.0, std::ceil((q.z + r - z0) * tpm)));
    for (int v = v0; v <= v1; ++v) {
      for (int u = u0; u <= u1; ++u) {
        const double px = x0 + (u + 0.5) / tpm, pz = z0 + (v + 0.5) / tpm;
        const std::size_t k = idx(v * width + u);
        if (out_.edge[k] >= 0 && (px - q.x) * (px - q.x) + (pz - q.z) * (pz - q.z) < q.r2) out_.data[k * 4 + 1] = -std::fabs(out_.data[k * 4 + 1]);
      }
    }
  }
  return std::move(out_);
}

FieldWindow field_window(std::shared_ptr<const RoadGraph> graph, double x0, double z0, int width, int height, double tpm, double reach) {
  return FieldWindowSteps(std::move(graph), x0, z0, width, height, tpm, reach).finish();
}

std::vector<std::uint8_t> save_chunk(const FieldChunk& c) {
  PlainWriter w;
  w.value(c.cx);
  w.value(c.cz);
  w.array(c.data);
  w.array(c.edge);
  return w.take();
}

FieldChunk load_chunk(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  FieldChunk c;
  c.cx = r.value<int>();
  c.cz = r.value<int>();
  c.data = r.array<float>();
  c.edge = r.array<std::int32_t>();
  return c;
}

}  // namespace keel
