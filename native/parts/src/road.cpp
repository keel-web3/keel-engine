// keel/road: a path through points, a field window over a city, and locate, the small call a driver makes each frame.
#include <cstring>
#include <memory>
#include <vector>

#include "keel/road.hpp"
#include "kp.hpp"

namespace {
constexpr keel::RoadClass kClasses[] = {keel::RoadClass::highway, keel::RoadClass::arterial, keel::RoadClass::street, keel::RoadClass::alley, keel::RoadClass::ramp, keel::RoadClass::freeway};

std::vector<std::shared_ptr<const keel::RoadGraph>> graphs;
keel::FieldWindow window;
struct {
  std::shared_ptr<const keel::RoadGraph> graph;
  double x0 = 0, z0 = 0, tpm = 1, reach = 0;
  int width = 0, height = 0;
} held_window;

keel::Path made, slot;
std::vector<double> held_px, held_pz;
keel::PathOptions held_options;

double located[3];
double held_x = 0, held_z = 0;
int held_hint = -1;

std::vector<double> take(const double* at, int n) { return {at, at + n}; }
}  // namespace

/** nodes: id, x, z. edges: id, a, b, class, half, lanes, one way, bridge, samples, closed. samples: x, z, yaw, curve of each edge, whole. */
KP_EXPORT int kp_graph_new(const double* nodes, int node_count, const double* edges, int edge_count, const double* samples, const int* at_counts, const int* at_list, const double* bounds) {
  auto g = std::make_shared<keel::RoadGraph>();
  for (int i = 0; i < node_count; i += 1) g->nodes.push_back({static_cast<int>(nodes[i * 3]), nodes[i * 3 + 1], nodes[i * 3 + 2]});
  for (int i = 0; i < edge_count; i += 1) {
    const double* e = edges + i * 10;
    const int len = static_cast<int>(e[8]);
    auto p = std::make_shared<keel::Path>();
    p->x = take(samples, len); p->z = take(samples + len, len); p->yaw = take(samples + len * 2, len); p->curve = take(samples + len * 3, len);
    p->length = len; p->closed = e[9] != 0;
    samples += static_cast<std::size_t>(len) * 4;
    keel::RoadEdge edge;
    edge.id = static_cast<int>(e[0]); edge.a = static_cast<int>(e[1]); edge.b = static_cast<int>(e[2]);
    edge.cls = kClasses[static_cast<int>(e[3])]; edge.path = std::move(p); edge.half = e[4]; edge.lanes = static_cast<int>(e[5]);
    edge.one_way = e[6] != 0; edge.bridge = e[7] != 0;
    g->edges.push_back(std::move(edge));
  }
  for (int i = 0; i < node_count; i += 1) {
    g->at.emplace_back(at_list, at_list + at_counts[i]);
    at_list += at_counts[i];
  }
  std::memcpy(g->bounds.data(), bounds, sizeof(double) * 4);
  graphs.push_back(std::move(g));
  return static_cast<int>(graphs.size()) - 1;
}
KP_EXPORT void kp_graph_free(int id) { graphs[static_cast<std::size_t>(id)].reset(); }

KP_EXPORT int kp_field_window(int graph, double x0, double z0, int width, int height, double tpm, double reach) {
  KP_GUARD(window = keel::field_window(graphs[static_cast<std::size_t>(graph)], x0, z0, width, height, tpm, reach);)
}
KP_EXPORT const float* kp_window_data() { return window.data.data(); }
KP_EXPORT const std::int32_t* kp_window_edge() { return window.edge.data(); }
KP_EXPORT void kp_window_prepare(double x0, double z0, int width, int height, double tpm, double reach) {
  held_window = {graphs.back(), x0, z0, tpm, reach, width, height};
}
KP_EXPORT float kp_window_repeat(int n) {
  float sum = 0;
  for (int i = 0; i < n; i += 1) {
    const keel::FieldWindow w = keel::field_window(held_window.graph, held_window.x0, held_window.z0, held_window.width, held_window.height, held_window.tpm, held_window.reach);
    sum += w.data[static_cast<std::size_t>(i) % w.data.size()];
  }
  return sum;
}

KP_EXPORT int kp_path_through(const double* px, const double* pz, int n, int closed, int per, int smooth) {
  KP_GUARD(keel::PathOptions o; o.closed = closed != 0; o.per = per; o.smooth = smooth; made = keel::path_through({px, static_cast<std::size_t>(n)}, {pz, static_cast<std::size_t>(n)}, o);)
}
KP_EXPORT int kp_path_length() { return made.length; }
KP_EXPORT const double* kp_path_x() { return made.x.data(); }
KP_EXPORT const double* kp_path_z() { return made.z.data(); }
KP_EXPORT const double* kp_path_yaw() { return made.yaw.data(); }
KP_EXPORT const double* kp_path_curve() { return made.curve.data(); }
KP_EXPORT void kp_path_prepare(const double* px, const double* pz, int n, int closed, int per, int smooth) {
  held_px = take(px, n); held_pz = take(pz, n);
  held_options = {}; held_options.closed = closed != 0; held_options.per = per; held_options.smooth = smooth;
}
KP_EXPORT double kp_path_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::path_through(held_px, held_pz, held_options).x.back();
  return sum;
}

/** The one path locate reads. A new path crosses once; the next call on it doesn't. */
KP_EXPORT void kp_slot_set(const double* x, const double* z, const double* yaw, const double* curve, int length, int closed) {
  slot.x = take(x, length); slot.z = take(z, length); slot.yaw = take(yaw, length); slot.curve = take(curve, length);
  slot.length = length; slot.closed = closed != 0;
}
KP_EXPORT const double* kp_located() { return located; }
KP_EXPORT void kp_locate(double x, double z, int hint) {
  const keel::PathAt a = keel::locate(slot, x, z, hint);
  located[0] = a.s; located[1] = a.d; located[2] = a.i;
}
KP_EXPORT void kp_locate_prepare(double x, double z, int hint) { held_x = x; held_z = z; held_hint = hint; }
KP_EXPORT double kp_locate_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::locate(slot, held_x + i * 1e-9, held_z, held_hint).s;
  return sum;
}
