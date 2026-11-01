// keel-modules' tree-growth: a tree grown in the part stays there, so a frame of it costs no copy of the model.
#include "keel/tree_growth.hpp"
#include "kp.hpp"

namespace {
using keel::LeafSlots;
using keel::TreeFrame;
using keel::TreeModel;

struct Held {
  TreeModel model;
};
Held* last = nullptr;
TreeFrame frame;
keel::GrowInput held_input;
struct SlotTable {
  int count;
  const void* node;
  const void* dx;
  const void* dy;
  const void* dz;
  const void* rank;
  const void* size;
  const void* tone;
};
struct ModelTable {
  int count;
  const void* parent;
  const void* x;
  const void* y;
  const void* z;
  const void* order;
  const void* birth;
  const void* span;
  const void* dead_at;
  const void* shed_at;
  const void* phase;
  SlotTable leaves, blossoms, fruit;
  int roots;
  const void* root_at;
} table;
struct FrameTable {
  const void* a[12];
} frame_table;
struct FrameNumbers {
  double cycle, height, scale, visible;
} numbers;
std::vector<double> root_numbers;
SlotTable slots_of(const LeafSlots& s) { return {s.count, s.node.data(), s.dx.data(), s.dy.data(), s.dz.data(), s.rank.data(), s.size.data(), s.tone.data()}; }
keel::GrowInput input_of(const char* species, std::size_t bytes, double seed, double max_nodes, const char* mix, std::size_t mix_bytes, const double* weights, int shares) {
  keel::GrowInput in;
  in.species = std::string(kp::text(species, bytes));
  in.seed = seed;
  if (max_nodes >= 0) in.max_nodes = max_nodes;
  if (shares >= 0) {
    std::map<std::string, double> m;
    std::string_view rest(mix, mix_bytes);
    for (int i = 0; i < shares; i += 1) {
      const std::size_t end = rest.find('\n');
      m[std::string(rest.substr(0, end))] = weights[i];
      rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
    }
    in.mix = std::move(m);
  }
  return in;
}
}  // namespace

/** max_nodes < 0: none given. shares < 0: no mix; else names joined by newlines. */
KP_EXPORT int kp_grow(const char* species, std::size_t bytes, double seed, double max_nodes, const char* mix, std::size_t mix_bytes, const double* weights, int shares) {
  KP_GUARD(
      last = new Held{keel::grow_tree(input_of(species, bytes, seed, max_nodes, mix, mix_bytes, weights, shares))};
      const TreeModel& m = last->model;
      table = {m.count, m.parent.data(), m.x.data(), m.y.data(), m.z.data(), m.order.data(), m.birth.data(), m.span.data(), m.dead_at.data(), m.shed_at.data(), m.phase.data(), slots_of(m.leaves), slots_of(m.blossoms), slots_of(m.fruit), static_cast<int>(m.roots.size()), nullptr};
      root_numbers.clear();
      for (const auto& r : m.roots) { root_numbers.push_back(r.angle); root_numbers.push_back(r.reach); }
      table.root_at = root_numbers.data();)
}
KP_EXPORT Held* kp_grown() { return last; }
KP_EXPORT const ModelTable* kp_grown_table() { return &table; }
KP_EXPORT double kp_grown_seed(Held* h) { return h->model.seed; }
KP_EXPORT double kp_grown_cycles(Held* h) { return h->model.cycles; }
KP_EXPORT double kp_grown_mature(Held* h) { return h->model.mature_at; }
KP_EXPORT void kp_tree_free(Held* h) { delete h; }

KP_EXPORT void kp_grow_prepare(const char* species, std::size_t bytes, double seed, double max_nodes) { held_input = input_of(species, bytes, seed, max_nodes, nullptr, 0, nullptr, -1); }
KP_EXPORT double kp_grow_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::grow_tree(held_input).count;
  return sum;
}

/** grand < 0: a natural tree. */
KP_EXPORT const FrameTable* kp_tree_frame(Held* h, double cycle, double ground, double grand) {
  keel::FrameOptions o;
  o.ground = ground;
  if (grand >= 0) o.grand = grand;
  frame = keel::tree_frame(h->model, cycle, o);
  const std::vector<float>* all[12] = {&frame.grow, &frame.radius, &frame.dead, &frame.fall, &frame.rot, &frame.tips, &frame.x, &frame.y, &frame.z, &frame.base_x, &frame.base_y, &frame.base_z};
  for (int i = 0; i < 12; i += 1) frame_table.a[i] = all[i]->data();
  numbers = {frame.cycle, frame.height, frame.scale, static_cast<double>(frame.visible)};
  return &frame_table;
}
KP_EXPORT const FrameNumbers* kp_tree_frame_numbers() { return &numbers; }
KP_EXPORT double kp_tree_frame_repeat(Held* h, int n, double cycle) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::tree_frame(h->model, cycle + i * 1e-9).height;
  return sum;
}
KP_EXPORT double kp_cycle_at(Held* h, double age, double span) { return keel::cycle_at(h->model, age, span); }
KP_EXPORT double kp_cycle_repeat(Held* h, int n, double age, double span) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::cycle_at(h->model, age + i * 1e-9, span);
  return sum;
}
