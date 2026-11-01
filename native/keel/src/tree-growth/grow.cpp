// The simulation of tree-growth's index.ts, function for function, and the model it leaves. Order of draws is the TS's: each is taken
// into a name first. killBranch's stack, like every shadow cast, runs in the TS's order: a float grid rounds by order.
#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "grow_detail.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"
#include "keel/tree_growth.hpp"

namespace keel {

double TreeRandom::operator()() {
  state_ += 0x6d2b79f5U;
  std::uint32_t t = state_;
  t = (t ^ (t >> 15)) * (t | 1U);
  t ^= t + (t ^ (t >> 7)) * (t | 61U);
  return static_cast<double>((t ^ (t >> 14))) / 4294967296.0;
}

std::uint32_t to_u32(double value) {
  if (!std::isfinite(value)) return 0;
  double m = std::fmod(std::trunc(value), 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::uint32_t>(m);
}

namespace tree {

Vec rotate(const Vec& v, const Vec& axis, double angle) {
  const double cos = jsmath::cos(angle), sin = jsmath::sin(angle);
  const Vec k = cross(axis, v);
  const double dot = axis.x * v.x + axis.y * v.y + axis.z * v.z;
  return {v.x * cos + k.x * sin + axis.x * dot * (1 - cos), v.y * cos + k.y * sin + axis.y * dot * (1 - cos), v.z * cos + k.z * sin + axis.z * dot * (1 - cos)};
}

Vec perpendicular(const Vec& a) { return normalize(std::fabs(a.y) < 0.9 ? cross(a, {0, 1, 0}) : cross(a, {1, 0, 0})); }

namespace {

void leaflet(LeafSlots& slots, int index, const Vec& heading, double spread, double hang, TreeRandom& random) {
  const Vec side = normalize(cross(heading, {0, 1, 0}), perpendicular(heading));
  const double sign = index % 2 == 0 ? 1 : -1;
  const double reach = spread * (0.25 + 0.75 * random());
  const double along = (random() - 0.5) * spread * 0.6;
  const auto i = static_cast<std::size_t>(index);
  slots.dx[i] = static_cast<float>(side.x * sign * reach + heading.x * along);
  slots.dy[i] = static_cast<float>(side.y * sign * reach + heading.y * along - hang * jsmath::pow(reach / spread, 2));
  slots.dz[i] = static_cast<float>(side.z * sign * reach + heading.z * along);
  slots.rank[i] = static_cast<float>(random());
  slots.size[i] = static_cast<float>(0.7 + random() * 0.3);
  slots.tone[i] = static_cast<std::uint8_t>(std::floor(random() * 3));
}

}  // namespace

LeafSlots leaf_slots(const SlotSource& source, double per_node, double spread, double hang, std::uint32_t seed, const std::function<bool(int)>& eligible) {
  TreeRandom random(seed);
  LeafSlots slots;
  for (int node = 0; node < source.count; node += 1)
    if (eligible(node))
      for (int index = 0; index < per_node; index += 1) slots.node.push_back(node);
  const auto count = slots.node.size();
  slots.count = static_cast<int>(count);
  slots.dx.assign(count, 0);
  slots.dy.assign(count, 0);
  slots.dz.assign(count, 0);
  slots.rank.assign(count, 0);
  slots.size.assign(count, 0);
  slots.tone.assign(count, 0);
  for (int index = 0; index < slots.count; index += 1) {
    const auto i = static_cast<std::size_t>(index);
    const Vec heading = source.heading(slots.node[i]);
    if (source.palm && hang > 0) {
      leaflet(slots, index, heading, spread, hang, random);
      continue;
    }
    const double theta = random() * kPi * 2;
    const double lift = random() * 2 - 1;
    const double ring = std::sqrt(1 - lift * lift) * jsmath::cbrt(random());
    double drop = 0;
    if (hang > 0) drop = hang * (std::fmod(index, per_node) / per_node) * (0.6 + random() * 0.4);
    slots.dx[i] = static_cast<float>((jsmath::cos(theta) * ring + heading.x * 0.45) * spread * (drop > 0 ? 0.5 : 1));
    slots.dy[i] = static_cast<float>((lift * 0.7 + heading.y * 0.45 + 0.18) * spread - drop);
    slots.dz[i] = static_cast<float>((jsmath::sin(theta) * ring + heading.z * 0.45) * spread * (drop > 0 ? 0.5 : 1));
    slots.rank[i] = static_cast<float>(random());
    slots.size[i] = static_cast<float>(0.82 + random() * 0.36);
    slots.tone[i] = static_cast<std::uint8_t>(std::floor(random() * 3));
  }
  return slots;
}

}  // namespace tree

namespace {

using tree::add;
using tree::at;
using tree::clamp01;
using tree::cross;
using tree::length_of;
using tree::normalize;
using tree::perpendicular;
using tree::ramp;
using tree::rotate;
using tree::Vec;

constexpr double kOpen = std::numeric_limits<double>::infinity();
constexpr int kGridX = 84, kGridY = 96, kShadowDepth = 7;
constexpr double kShadowFalloff = 1.75, kLightFull = 4.2;
constexpr double kOldAgeKeep = 0.84, kLivingAtPrime = 0.5;

struct Bud {
  int node = 0;
  Vec dir;
  bool terminal = false, alive = true;
  double light = 0, vigor = 0;
};

struct Sim {
  Species species;
  TreeRandom random{0};
  std::vector<float> shadow;
  double max_nodes = 0;
  std::vector<Vec> pos, dir;
  std::vector<int> parent, order;
  std::vector<double> birth, span;
  std::vector<int> main;
  std::vector<double> dead_at, shed_at;
  std::vector<int> weak;
  std::vector<std::vector<int>> children;
  std::vector<Bud> buds;
  std::vector<std::vector<int>> node_buds;
  double height = 0;
  int n() const { return static_cast<int>(pos.size()); }
};

int cell_of(const Vec& p) {
  const double ix = jsmath::round(p.x) + kGridX / 2, iy = jsmath::round(p.y) + 2, iz = jsmath::round(p.z) + kGridX / 2;
  if (ix < 0 || iz < 0 || iy < 0 || ix >= kGridX || iz >= kGridX || iy >= kGridY) return -1;
  return (static_cast<int>(iy) * kGridX + static_cast<int>(iz)) * kGridX + static_cast<int>(ix);
}

void cast_shadow(Sim& sim, const Vec& p, double sign) {
  const int center = cell_of(p);
  if (center < 0) return;
  const int ix = center % kGridX, iz = (center / kGridX) % kGridX, iy = center / (kGridX * kGridX);
  for (int q = 0; q <= kShadowDepth && iy - q >= 0; q += 1) {
    const double amount = sign * jsmath::pow(kShadowFalloff, -static_cast<double>(q));
    const int reach = std::min(q, 3);
    for (int oz = -reach; oz <= reach; oz += 1) {
      const int row = ((iy - q) * kGridX + std::min(kGridX - 1, std::max(0, iz + oz))) * kGridX;
      for (int ox = -reach; ox <= reach; ox += 1) {
        const int index = row + std::min(kGridX - 1, std::max(0, ix + ox));
        float& cell = sim.shadow[static_cast<std::size_t>(index)];
        cell = static_cast<float>(js::max(0, static_cast<double>(cell) + amount));
      }
    }
  }
}

double shadow_at(const Sim& sim, const Vec& p) {
  const int index = cell_of(p);
  return index < 0 ? kLightFull * 2 : static_cast<double>(sim.shadow[static_cast<std::size_t>(index)]);
}

double exposure(const Sim& sim, const Vec& p) { return clamp01((kLightFull - shadow_at(sim, p) + 1) / kLightFull); }

Vec light_direction(const Sim& sim, const Vec& p) {
  const auto sample = [&](double dx, double dy, double dz) { return shadow_at(sim, {p.x + dx * 2, p.y + dy * 2, p.z + dz * 2}); };
  const Vec gradient{sample(1, 0, 0) - sample(-1, 0, 0), sample(0, 1, 0) - sample(0, -1, 0), sample(0, 0, 1) - sample(0, 0, -1)};
  return normalize({-gradient.x, -gradient.y + 0.35, -gradient.z});
}

int add_node(Sim& sim, int parent, const Vec& pos, const Vec& dir, int order, double birth, double span, bool main) {
  const int index = sim.n();
  sim.pos.push_back(pos);
  sim.dir.push_back(dir);
  sim.parent.push_back(parent);
  sim.order.push_back(order);
  sim.birth.push_back(birth);
  sim.span.push_back(span);
  sim.main.push_back(main ? 1 : 0);
  sim.dead_at.push_back(kOpen);
  sim.shed_at.push_back(kOpen);
  sim.weak.push_back(0);
  sim.children.emplace_back();
  sim.node_buds.emplace_back();
  if (parent >= 0) sim.children[static_cast<std::size_t>(parent)].push_back(index);
  sim.height = js::max(sim.height, pos.y);
  cast_shadow(sim, pos, 1);
  return index;
}

void add_bud(Sim& sim, int node, const Vec& dir, bool terminal) {
  sim.node_buds[static_cast<std::size_t>(node)].push_back(static_cast<int>(sim.buds.size()));
  Bud bud;
  bud.node = node;
  bud.dir = dir;
  bud.terminal = terminal;
  sim.buds.push_back(bud);
}

void set_lateral_buds(Sim& sim, int node, const Vec& axis, double turn, bool shoot_end) {
  const Species& species = sim.species;
  const double angle = (species.angle * kPi) / 180;
  const Vec side = perpendicular(axis);
  if (species.whorl > 0 && at(sim.order, node) > 0) {
    if (!shoot_end) return;
    const Vec flat_side = normalize(cross(axis, {0, 1, 0}), side);
    for (const double sign : {-1.0, 1.0}) add_bud(sim, node, normalize(add({axis.x * 0.7, axis.y * 0.7, axis.z * 0.7}, flat_side, sign * 0.7)), false);
    return;
  }
  if (species.whorl > 0) {
    if (!shoot_end) return;
    for (int index = 0; index < species.whorl; index += 1) {
      const double around = turn + (index / species.whorl) * kPi * 2 + (sim.random() - 0.5) * 0.4;
      add_bud(sim, node, normalize(rotate(rotate(axis, side, angle), axis, around)), false);
    }
    return;
  }
  const double around = turn + (sim.random() - 0.5) * 0.3;
  const double tilt = angle * (0.85 + sim.random() * 0.3);
  add_bud(sim, node, normalize(rotate(rotate(axis, side, tilt), axis, around)), false);
}

Vec tropism(const Sim& sim, const Vec& heading, int order, double y) {
  const Species& species = sim.species;
  const bool flatten = y > species.ceiling;
  if (order == 0 && !flatten) return {0, species.up, 0};
  const Vec level{heading.x, 0, heading.z};
  const Vec horizontal = normalize(level, {1, 0, 0});
  const double droop = species.lateral_up - (order >= 2 ? species.weep * std::min(order - 1, 2) : 0);
  const double flat = flatten ? js::max(species.flat, 0.6) : species.flat;
  return {(horizontal.x - heading.x) * flat, droop + (flatten ? -0.1 : 0) + (horizontal.y - heading.y) * flat, (horizontal.z - heading.z) * flat};
}

void grow_shoot(Sim& sim, const Bud bud, int count, double cycle) {
  const Species& species = sim.species;
  int node = bud.node;
  Vec heading = bud.dir;
  const int order = at(sim.order, node) + (bud.terminal ? 0 : 1);
  double turn = sim.random() * kPi * 2;
  for (int step = 0; step < count && sim.n() < sim.max_nodes; step += 1) {
    const Vec from = sim.pos[static_cast<std::size_t>(node)];
    const double light = order >= 2 ? species.light / (1 + species.weep * 4) : species.light;
    const Vec pull = add(add({heading.x * species.straight, heading.y * species.straight, heading.z * species.straight}, light_direction(sim, from), light), tropism(sim, heading, order, from.y));
    heading = normalize(pull, heading);
    const Vec to = add(from, heading, 0.88 + sim.random() * 0.24);
    if (to.y < 0.6 || cell_of(to) < 0) return;
    node = add_node(sim, node, to, heading, order, cycle + static_cast<double>(step) / count, 1.0 / count, bud.terminal || step > 0);
    turn += (species.divergence * kPi) / 180;
    set_lateral_buds(sim, node, heading, turn, step == count - 1);
  }
  if (node != bud.node) add_bud(sim, node, heading, true);
}

double crown_reach(const Sim& sim, double y) {
  const double cone = sim.species.cone;
  return sim.species.spread * js::max(sim.height, 6) * (1 - cone * clamp01(y / js::max(sim.height, 1))) + 0.6 * cone;
}

void gather_light(Sim& sim, std::vector<double>& light, std::vector<double>& bud_count) {
  for (Bud& bud : sim.buds) {
    const Vec& p = sim.pos[static_cast<std::size_t>(bud.node)];
    const double reach = crown_reach(sim, p.y);
    const double envelope = clamp01(1 - (dhypot(p.x, p.z) - reach) / 1.5);
    bud.light = bud.alive ? exposure(sim, p) * envelope : 0;
  }
  light.assign(static_cast<std::size_t>(sim.n()), 0);
  bud_count.assign(static_cast<std::size_t>(sim.n()), 0);
  for (int node = sim.n() - 1; node >= 0; node -= 1) {
    double sum = 0, buds = 0;
    for (const int index : sim.node_buds[static_cast<std::size_t>(node)]) {
      const Bud& bud = sim.buds[static_cast<std::size_t>(index)];
      if (bud.alive) {
        sum += bud.light;
        buds += 1;
      }
    }
    for (const int child : sim.children[static_cast<std::size_t>(node)]) {
      if (at(sim.dead_at, child) != kOpen) continue;
      sum += at(light, child);
      buds += at(bud_count, child);
    }
    light[static_cast<std::size_t>(node)] = sum;
    bud_count[static_cast<std::size_t>(node)] = buds;
  }
}

void split_vigor(Sim& sim, int node, double vigor, const std::vector<double>& light, std::vector<double>& incoming) {
  const double lambda = sim.species.apical;
  std::vector<std::pair<int, double>> main_targets, side_targets;
  for (const int child : sim.children[static_cast<std::size_t>(node)]) {
    if (at(sim.dead_at, child) != kOpen) continue;
    (at(sim.main, child) == 1 ? main_targets : side_targets).emplace_back(child, at(light, child));
  }
  for (const int index : sim.node_buds[static_cast<std::size_t>(node)]) {
    const Bud& bud = sim.buds[static_cast<std::size_t>(index)];
    if (bud.alive) (bud.terminal ? main_targets : side_targets).emplace_back(-1 - index, bud.light);
  }
  double main_light = 0, side_light = 0;
  for (const auto& entry : main_targets) main_light += entry.second;
  for (const auto& entry : side_targets) side_light += entry.second;
  const double total = lambda * main_light + (1 - lambda) * side_light;
  if (total <= 0) return;
  const auto give = [&](const std::vector<std::pair<int, double>>& targets, double share, double sum) {
    for (const auto& [target, value] : targets) {
      const double amount = sum > 0 ? (share * value) / sum : 0;
      if (target >= 0) incoming[static_cast<std::size_t>(target)] = amount;
      else sim.buds[static_cast<std::size_t>(-1 - target)].vigor = amount;
    }
  };
  give(main_targets, (vigor * lambda * main_light) / total, main_light);
  give(side_targets, (vigor * (1 - lambda) * side_light) / total, side_light);
}

void distribute_vigor(Sim& sim, const std::vector<double>& light, double vigor_scale) {
  std::vector<double> incoming(static_cast<std::size_t>(sim.n()), 0);
  for (Bud& bud : sim.buds) bud.vigor = 0;
  incoming[0] = sim.species.vigor * vigor_scale * at(light, 0);
  for (int node = 0; node < sim.n(); node += 1) {
    if (at(sim.dead_at, node) != kOpen) continue;
    split_vigor(sim, node, at(incoming, node), light, incoming);
  }
}

/** Returns how many nodes died. */
int kill_branch(Sim& sim, int root, double cycle) {
  std::vector<int> stack{root};
  int size = 0;
  while (!stack.empty()) {
    const int node = stack.back();
    stack.pop_back();
    if (at(sim.dead_at, node) != kOpen) continue;
    sim.dead_at[static_cast<std::size_t>(node)] = cycle;
    size += 1;
    cast_shadow(sim, sim.pos[static_cast<std::size_t>(node)], -1);
    for (const int index : sim.node_buds[static_cast<std::size_t>(node)]) sim.buds[static_cast<std::size_t>(index)].alive = false;
    const auto& children = sim.children[static_cast<std::size_t>(node)];
    stack.insert(stack.end(), children.begin(), children.end());
  }
  const double draw = sim.random();
  sim.shed_at[static_cast<std::size_t>(root)] = cycle + 0.5 + draw * 1.1 + jsmath::log2(1 + size) * 0.55;
  return size;
}

void prune(Sim& sim, const std::vector<double>& light, const std::vector<double>& bud_count, double cycle, double threshold) {
  for (int node = 1; node < sim.n(); node += 1) {
    if (at(sim.main, node) == 1 || at(sim.dead_at, node) != kOpen) continue;
    const double buds = at(bud_count, node);
    const double efficiency = buds > 0 ? at(light, node) / buds : 0;
    sim.weak[static_cast<std::size_t>(node)] = efficiency < threshold ? at(sim.weak, node) + 1 : 0;
    if (at(sim.weak, node) >= 3 && cycle - at(sim.birth, node) > 1.5) kill_branch(sim, node, cycle);
  }
}

void lift_crown(Sim& sim, double cycle) {
  const double below = sim.species.lift * sim.height;
  if (below <= 0) return;
  for (int node = 1; node < sim.n(); node += 1) {
    if (at(sim.order, node) != 1 || at(sim.order, at(sim.parent, node)) != 0 || at(sim.dead_at, node) != kOpen) continue;
    if (sim.pos[static_cast<std::size_t>(node)].y < below && sim.random() < 0.5) kill_branch(sim, node, cycle);
  }
}

void clear_trunk(Sim& sim) {
  const double clear = sim.species.crown_at * sim.height;
  for (Bud& bud : sim.buds) {
    if (!bud.alive || bud.terminal) continue;
    if (at(sim.order, bud.node) == 0 && sim.pos[static_cast<std::size_t>(bud.node)].y < clear) bud.alive = false;
  }
}

void grow_cycle(Sim& sim, double cycle, double vigor_scale, double shed, double allowed) {
  std::vector<double> light, bud_count;
  clear_trunk(sim);
  gather_light(sim, light, bud_count);
  distribute_vigor(sim, light, vigor_scale);
  std::vector<std::pair<int, int>> shoots;
  for (std::size_t i = 0; i < sim.buds.size(); i += 1) {
    const Bud& bud = sim.buds[i];
    if (!bud.alive) continue;
    const double count = js::min(bud.terminal && at(sim.order, bud.node) == 0 ? sim.species.max_shoot : sim.species.side_shoot, std::floor(bud.vigor));
    if (count >= 1) shoots.emplace_back(static_cast<int>(i), static_cast<int>(count));
  }
  double wanted = 0;
  for (const auto& entry : shoots) wanted += entry.second;
  const double share = wanted > allowed ? js::max(0, allowed) / wanted : 1;
  for (const auto& [index, count] : shoots) {
    const int trimmed = share < 1 ? static_cast<int>(std::floor(count * share + sim.random())) : count;
    if (trimmed < 1) continue;
    sim.buds[static_cast<std::size_t>(index)].alive = false;
    const Bud bud = sim.buds[static_cast<std::size_t>(index)];
    grow_shoot(sim, bud, trimmed, cycle);
  }
  prune(sim, light, bud_count, cycle, shed);
  lift_crown(sim, cycle);
}

int leader_top(const Sim& sim) {
  int top = 0;
  double height = 0;
  for (int node = 0; node < sim.n(); node += 1) {
    const double y = sim.pos[static_cast<std::size_t>(node)].y;
    if (at(sim.order, node) == 0 && y > height) {
      top = node;
      height = y;
    }
  }
  return top;
}

void kill_leader_top(Sim& sim, double cycle) {
  int node = leader_top(sim);
  for (int step = 0; step < 6 && node > 0; step += 1) node = at(sim.parent, node);
  if (node > 0 && sim.pos[static_cast<std::size_t>(node)].y > sim.height * 0.6) kill_branch(sim, node, cycle);
}

void die_back(Sim& sim, double cycle, double share) {
  std::vector<double> light, bud_count;
  gather_light(sim, light, bud_count);
  std::vector<std::pair<int, double>> candidates;
  int living = 0;
  for (int node = 1; node < sim.n(); node += 1) {
    if (at(sim.dead_at, node) != kOpen) continue;
    living += 1;
    const double buds = at(bud_count, node);
    if (at(sim.main, node) == 0 && buds > 0 && buds < 40) {
      const double score = at(light, node) / buds - sim.random() * 0.15;
      candidates.emplace_back(node, score);
    }
  }
  std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
  int killed = 0;
  for (const auto& entry : candidates) {
    if (killed >= living * share) break;
    if (at(sim.dead_at, entry.first) != kOpen) continue;
    killed += kill_branch(sim, entry.first, cycle);
  }
}

double decline_allowance(const Sim& sim, double decline) {
  const double room = js::max(0, sim.max_nodes - sim.n());
  return room * 0.13 * jsmath::pow(1 - decline, 1.1);
}

void decline_cycle(Sim& sim, double cycle, double decline) {
  if (decline > 0.3 && decline <= 0.3 + 1 / (sim.species.cycles * 0.28)) kill_leader_top(sim, cycle);
  die_back(sim, cycle, 0.03 + decline * decline * 0.3);
  grow_cycle(sim, cycle, js::max(0.3, 1 - decline * 0.9), sim.species.shed + decline * 0.2, decline_allowance(sim, decline));
}

double growth_allowance(const Sim& sim, double cycle, double mature_at) {
  const double life = js::min(1, cycle / mature_at);
  double living = 0;
  for (const double value : sim.dead_at)
    if (value == kOpen) living += 1;
  const double target = sim.max_nodes * kLivingAtPrime * (0.08 + 0.92 * life);
  const double room = sim.max_nodes * kOldAgeKeep - sim.n();
  return js::min(room, js::max(target - living, living * 0.015));
}

void grow_frond(Sim& sim, int top, double around, double length, double cycle) {
  constexpr int segments = 8;
  const Vec out{jsmath::cos(around), 0, jsmath::sin(around)};
  const double lift = 1 - sim.random() * 0.5;
  const double sag = 1.6 + sim.random() * 0.4;
  int node = top;
  for (int step = 0; step < segments; step += 1) {
    const Vec heading = normalize({out.x, lift - (static_cast<double>(step) / (segments - 1)) * sag, out.z});
    node = add_node(sim, node, add(sim.pos[static_cast<std::size_t>(node)], heading, length / segments), heading, 1, cycle + step * 0.03, 0.2, false);
  }
}

}  // namespace

// ---------------------------------------------------------------- the stepper

struct TreeGrower::State {
  Sim sim;
  GrowInput input;
  double cycle = 1, mature_at = 0;
  int top = 0;
  Vec heading;
  double around = 0;
  bool finished = false;
};

TreeGrower::TreeGrower() : s_(std::make_unique<State>()) {}
TreeGrower::~TreeGrower() = default;
TreeGrower::TreeGrower(TreeGrower&&) noexcept = default;
TreeGrower& TreeGrower::operator=(TreeGrower&&) noexcept = default;

TreeGrower::TreeGrower(const GrowInput& input) : s_(std::make_unique<State>()) {
  State& st = *s_;
  st.input = input;
  Sim& sim = st.sim;
  sim.species = input.mix ? blend_species(*input.mix) : species_of(input.species);
  const std::uint32_t seed = to_u32(input.seed);
  sim.random = TreeRandom(seed ^ 0x7ee5U);
  sim.shadow.assign(static_cast<std::size_t>(kGridX * kGridX * kGridY), 0.0F);
  sim.max_nodes = js::max(64, js::min(input.max_nodes.value_or(4800), 6000));
  const Species& species = sim.species;
  st.mature_at = jsmath::round(species.cycles * 0.72);
  if (species.palm) {
    const double toward = sim.random() * kPi * 2;
    const double lean = species.palm->lean * (0.6 + sim.random() * 0.8);
    st.heading = normalize({jsmath::cos(toward) * lean, 1, jsmath::sin(toward) * lean});
    st.top = add_node(sim, -1, {0, 0.2, 0}, st.heading, 0, 0, 1, true);
    st.around = sim.random() * kPi * 2;
    return;
  }
  const double lx = (sim.random() - 0.5) * 0.12, lz = (sim.random() - 0.5) * 0.12;
  const Vec lean = normalize({lx, 1, lz});
  const int seedling = add_node(sim, -1, {lean.x, 1, lean.z}, lean, 0, 0, 1, true);
  add_bud(sim, seedling, lean, true);
}

double TreeGrower::cycle() const { return s_->cycle; }

bool TreeGrower::step() {
  State& st = *s_;
  Sim& sim = st.sim;
  const Species& species = sim.species;
  if (st.cycle >= species.cycles) return false;
  const double cycle = st.cycle, mature_at = st.mature_at;
  if (species.palm) {
    const PalmSpec& palm = *species.palm;
    const double life = js::min(1, cycle / mature_at);
    const double decline = cycle > mature_at ? (cycle - mature_at) / (species.cycles - mature_at) : 0;
    const double vigor = 1 - decline * 0.75;
    const double rise = (0.2 + 0.85 * ramp(cycle, 2, 6)) * vigor;
    for (int step = 0; step < 2; step += 1) {
      st.heading = normalize(add(st.heading, {0, 1, 0}, 0.05));
      st.top = add_node(sim, st.top, add(sim.pos[static_cast<std::size_t>(st.top)], st.heading, rise), st.heading, 0, cycle - 1 + step * 0.5, 0.5, true);
    }
    const double fronds = js::max(1, jsmath::round(palm.fronds * (1 - decline * 0.6)));
    for (int index = 0; index < fronds; index += 1) {
      st.around += (species.divergence * kPi) / 180;
      const int first = sim.n();
      grow_frond(sim, st.top, st.around, palm.frond * (0.15 + 0.85 * jsmath::pow(life, 0.8)) * (1 - decline * 0.35), cycle - 1 + index / fronds);
      const double dies = cycle + palm.frond_life * (0.8 + sim.random() * 0.4);
      for (int node = first; node < sim.n(); node += 1) sim.dead_at[static_cast<std::size_t>(node)] = dies;
      sim.shed_at[static_cast<std::size_t>(first)] = dies + 0.3 + sim.random() * 0.5;
    }
  } else if (cycle <= mature_at) {
    grow_cycle(sim, cycle, 1 + 1.6 / (1 + cycle * 0.4), species.shed, growth_allowance(sim, cycle, mature_at));
  } else {
    decline_cycle(sim, cycle, (cycle - mature_at) / (species.cycles - mature_at));
  }
  st.cycle += 1;
  return st.cycle < species.cycles;
}

namespace {

tree::SlotSource sim_source(const Sim& sim) {
  return {sim.n(), sim.species.palm.has_value(), [&sim](int node) { return node >= 0 && node < sim.n() ? sim.dir[static_cast<std::size_t>(node)] : Vec{0, 1, 0}; }};
}

bool frond_base(const Sim& sim, int node) { return at(sim.order, node) > 0 && at(sim.order, at(sim.parent, node)) == 0; }

LeafSlots ornament_slots(const Sim& sim, const std::optional<OrnamentSpec>& spec, double spread, std::uint32_t seed) {
  if (!spec) return tree::leaf_slots(sim_source(sim), 0, 0, 0, 0, [](int) { return false; });
  const bool palm = sim.species.palm.has_value();
  const double floor = spec->above * sim.height;
  return tree::leaf_slots(sim_source(sim), spec->per_node, spread, 0, seed, [&](int node) { return palm ? frond_base(sim, node) : at(sim.order, node) > 0 && sim.pos[static_cast<std::size_t>(node)].y >= floor; });
}

bool leaf_eligible(const Sim& sim, int node) {
  if (sim.species.palm) return at(sim.order, node) > 0 && !frond_base(sim, node);
  return at(sim.order, node) > 0 || at(sim.birth, node) < 4;
}

}  // namespace

TreeModel TreeGrower::finish() {
  while (step()) {
  }
  State& st = *s_;
  Sim& sim = st.sim;
  const Species& species = sim.species;
  if (!st.finished) {
    st.finished = true;
    if (species.palm) {
      for (int node = 0; node < sim.n(); node += 1) {
        const auto i = static_cast<std::size_t>(node);
        sim.dead_at[i] = js::min(sim.dead_at[i], species.cycles - 0.6);
        if (sim.shed_at[i] != kOpen) sim.shed_at[i] = js::min(sim.shed_at[i], species.cycles - 0.2);
      }
    } else {
      for (double& value : sim.dead_at)
        if (value == kOpen) value = species.cycles - 0.6;
    }
  }
  const std::uint32_t seed = to_u32(st.input.seed);
  const auto count = static_cast<std::size_t>(sim.n());
  const double scale = species.height / js::max(sim.height, 1);
  TreeRandom random(seed ^ 0x51abU);
  const int root_count = 5 + static_cast<int>(std::floor(random() * 3));
  TreeModel model;
  model.species = species;
  model.seed = seed;
  model.cycles = species.cycles;
  model.mature_at = st.mature_at;
  model.count = sim.n();
  model.parent = sim.parent;
  model.x.resize(count);
  model.y.resize(count);
  model.z.resize(count);
  model.order.resize(count);
  model.birth.resize(count);
  model.span.resize(count);
  model.dead_at.resize(count);
  model.shed_at.resize(count);
  model.phase.resize(count);
  for (std::size_t i = 0; i < count; i += 1) {
    model.x[i] = static_cast<float>(sim.pos[i].x * scale);
    model.y[i] = static_cast<float>(sim.pos[i].y * scale);
    model.z[i] = static_cast<float>(sim.pos[i].z * scale);
    model.order[i] = static_cast<std::uint8_t>(std::min(sim.order[i], 255));
    model.birth[i] = static_cast<float>(sim.birth[i]);
    model.span[i] = static_cast<float>(sim.span[i]);
    model.dead_at[i] = static_cast<float>(sim.dead_at[i]);
    model.shed_at[i] = sim.shed_at[i] == kOpen ? 1e9F : static_cast<float>(sim.shed_at[i]);
  }
  for (std::size_t i = 0; i < count; i += 1) model.phase[i] = static_cast<float>(random() * kPi * 2);
  model.leaves = tree::leaf_slots(sim_source(sim), species.leaf_slots, species.leaf_spread, species.hang, seed ^ 0x1eafU, [&](int node) { return leaf_eligible(sim, node); });
  model.blossoms = ornament_slots(sim, species.flower, species.leaf_spread * 0.8, seed ^ 0xb105U);
  model.fruit = ornament_slots(sim, species.fruit, species.leaf_spread * 0.7, seed ^ 0xf2017U);
  for (int index = 0; index < root_count; index += 1) {
    const double angle = (static_cast<double>(index) / root_count) * kPi * 2 + random() * 0.6;
    const double reach = 0.7 + random() * 0.6;
    model.roots.push_back({angle, reach});
  }
  return model;
}

TreeModel grow_tree(const GrowInput& input) { return TreeGrower(input).finish(); }

std::shared_ptr<const TreeModel> shared_tree(const GrowInput& input) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const TreeModel>> held;
  std::string key = input.species + '\0' + std::to_string(to_u32(input.seed)) + '\0' + (input.max_nodes ? std::to_string(*input.max_nodes) : "");
  if (input.mix)
    for (const auto& [id, weight] : *input.mix) key += '\0' + id + '=' + std::to_string(weight);
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[key].lock()) return hit;
  }
  auto made = std::make_shared<const TreeModel>(grow_tree(input));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[key].lock()) return raced;
  held[key] = made;
  return made;
}

// ---------------------------------------------------------------- plain bytes

namespace {

void write_input(PlainWriter& w, const GrowInput& input) {
  w.text(input.species);
  w.value(input.seed);
  w.value(static_cast<std::uint8_t>(input.max_nodes.has_value()));
  w.value(input.max_nodes.value_or(0));
  w.value(static_cast<std::uint8_t>(input.mix.has_value()));
  w.value(static_cast<std::uint64_t>(input.mix ? input.mix->size() : 0));
  if (input.mix)
    for (const auto& [id, weight] : *input.mix) {
      w.text(id);
      w.value(weight);
    }
}

GrowInput read_input(PlainReader& r) {
  GrowInput input;
  input.species = r.text();
  input.seed = r.value<double>();
  const bool has_max = r.value<std::uint8_t>() != 0;
  const double max_nodes = r.value<double>();
  if (has_max) input.max_nodes = max_nodes;
  const bool has_mix = r.value<std::uint8_t>() != 0;
  const auto entries = r.value<std::uint64_t>();
  if (has_mix) input.mix.emplace();
  for (std::uint64_t i = 0; i < entries; i += 1) {
    std::string id = r.text();
    const double weight = r.value<double>();
    (*input.mix)[id] = weight;
  }
  return input;
}

void write_species(PlainWriter& w, const Species& s) {
  w.text(s.id);
  for (const double v : {s.cycles, s.height, s.apical, s.vigor, s.max_shoot, s.side_shoot, s.angle, s.divergence, s.whorl, s.straight, s.light, s.up, s.lateral_up, s.weep, s.flat, s.crown_at, s.lift, s.spread, s.cone, s.ceiling, s.shed, s.leaf_slots, s.leaf_spread, s.hang, s.radius_tip, s.pipe}) w.value(v);
  const auto ornament = [&](const std::optional<OrnamentSpec>& o) {
    w.value(static_cast<std::uint8_t>(o.has_value()));
    if (!o) return;
    w.text(o->kind);
    w.value(static_cast<std::uint8_t>(o->tip));
    w.value(o->per_node);
    w.value(o->window);
    w.value(o->from);
    w.value(o->above);
  };
  ornament(s.flower);
  ornament(s.fruit);
  w.value(static_cast<std::uint8_t>(s.evergreen));
  w.value(static_cast<std::uint8_t>(s.palm.has_value()));
  if (s.palm) w.value(*s.palm);
  w.value(s.phenology);
}

Species read_species(PlainReader& r) {
  Species s;
  s.id = r.text();
  for (double* v : {&s.cycles, &s.height, &s.apical, &s.vigor, &s.max_shoot, &s.side_shoot, &s.angle, &s.divergence, &s.whorl, &s.straight, &s.light, &s.up, &s.lateral_up, &s.weep, &s.flat, &s.crown_at, &s.lift, &s.spread, &s.cone, &s.ceiling, &s.shed, &s.leaf_slots, &s.leaf_spread, &s.hang, &s.radius_tip, &s.pipe}) *v = r.value<double>();
  const auto ornament = [&]() -> std::optional<OrnamentSpec> {
    if (r.value<std::uint8_t>() == 0) return std::nullopt;
    OrnamentSpec o;
    o.kind = r.text();
    o.tip = r.value<std::uint8_t>() != 0;
    o.per_node = r.value<double>();
    o.window = r.value<std::array<double, 4>>();
    o.from = r.value<double>();
    o.above = r.value<double>();
    return o;
  };
  s.flower = ornament();
  s.fruit = ornament();
  s.evergreen = r.value<std::uint8_t>() != 0;
  if (r.value<std::uint8_t>() != 0) s.palm = r.value<PalmSpec>();
  s.phenology = r.value<PhenologySpec>();
  return s;
}

void write_slots(PlainWriter& w, const LeafSlots& s) {
  w.value(s.count);
  w.array(s.node);
  w.array(s.dx);
  w.array(s.dy);
  w.array(s.dz);
  w.array(s.rank);
  w.array(s.size);
  w.array(s.tone);
}

LeafSlots read_slots(PlainReader& r) {
  LeafSlots s;
  s.count = r.value<int>();
  s.node = r.array<std::int32_t>();
  s.dx = r.array<float>();
  s.dy = r.array<float>();
  s.dz = r.array<float>();
  s.rank = r.array<float>();
  s.size = r.array<float>();
  s.tone = r.array<std::uint8_t>();
  return s;
}

}  // namespace

std::vector<std::uint8_t> save_tree(const TreeModel& m) {
  PlainWriter w;
  w.text("keel-tree-growth@1");
  write_species(w, m.species);
  w.value(m.seed);
  w.value(m.cycles);
  w.value(m.mature_at);
  w.value(m.count);
  w.array(m.parent);
  w.array(m.x);
  w.array(m.y);
  w.array(m.z);
  w.array(m.order);
  w.array(m.birth);
  w.array(m.span);
  w.array(m.dead_at);
  w.array(m.shed_at);
  w.array(m.phase);
  write_slots(w, m.leaves);
  write_slots(w, m.blossoms);
  write_slots(w, m.fruit);
  w.array(m.roots);
  return w.take();
}

TreeModel load_tree(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  if (r.text() != "keel-tree-growth@1") throw std::runtime_error("not a saved tree");
  TreeModel m;
  m.species = read_species(r);
  m.seed = r.value<std::uint32_t>();
  m.cycles = r.value<double>();
  m.mature_at = r.value<double>();
  m.count = r.value<int>();
  m.parent = r.array<std::int32_t>();
  m.x = r.array<float>();
  m.y = r.array<float>();
  m.z = r.array<float>();
  m.order = r.array<std::uint8_t>();
  m.birth = r.array<float>();
  m.span = r.array<float>();
  m.dead_at = r.array<float>();
  m.shed_at = r.array<float>();
  m.phase = r.array<float>();
  m.leaves = read_slots(r);
  m.blossoms = read_slots(r);
  m.fruit = read_slots(r);
  m.roots = r.array<TreeRoot>();
  return m;
}

std::vector<std::uint8_t> TreeGrower::save() const {
  const State& st = *s_;
  const Sim& sim = st.sim;
  PlainWriter w;
  w.text("keel-tree-grower@1");
  write_input(w, st.input);
  write_species(w, sim.species);
  w.value(sim.random.state());
  w.value(sim.max_nodes);
  w.value(sim.height);
  w.array(sim.shadow);
  w.array(sim.pos);
  w.array(sim.dir);
  w.array(sim.parent);
  w.array(sim.order);
  w.array(sim.birth);
  w.array(sim.span);
  w.array(sim.main);
  w.array(sim.dead_at);
  w.array(sim.shed_at);
  w.array(sim.weak);
  for (const auto& list : sim.children) w.array(list);
  w.value(static_cast<std::uint64_t>(sim.buds.size()));
  for (const Bud& bud : sim.buds) {
    w.value(bud.node);
    w.value(bud.dir);
    w.value(static_cast<std::uint8_t>(bud.terminal));
    w.value(static_cast<std::uint8_t>(bud.alive));
    w.value(bud.light);
    w.value(bud.vigor);
  }
  for (const auto& list : sim.node_buds) w.array(list);
  w.value(st.cycle);
  w.value(st.mature_at);
  w.value(st.top);
  w.value(st.heading);
  w.value(st.around);
  return w.take();
}

TreeGrower TreeGrower::load(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  if (r.text() != "keel-tree-grower@1") throw std::runtime_error("not a saved grower");
  TreeGrower out;
  State& st = *out.s_;
  Sim& sim = st.sim;
  st.input = read_input(r);
  sim.species = read_species(r);
  sim.random.state(r.value<std::uint32_t>());
  sim.max_nodes = r.value<double>();
  sim.height = r.value<double>();
  sim.shadow = r.array<float>();
  sim.pos = r.array<Vec>();
  sim.dir = r.array<Vec>();
  sim.parent = r.array<int>();
  sim.order = r.array<int>();
  sim.birth = r.array<double>();
  sim.span = r.array<double>();
  sim.main = r.array<int>();
  sim.dead_at = r.array<double>();
  sim.shed_at = r.array<double>();
  sim.weak = r.array<int>();
  sim.children.resize(sim.pos.size());
  for (auto& list : sim.children) list = r.array<int>();
  sim.buds.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (Bud& bud : sim.buds) {
    bud.node = r.value<int>();
    bud.dir = r.value<Vec>();
    bud.terminal = r.value<std::uint8_t>() != 0;
    bud.alive = r.value<std::uint8_t>() != 0;
    bud.light = r.value<double>();
    bud.vigor = r.value<double>();
  }
  sim.node_buds.resize(sim.pos.size());
  for (auto& list : sim.node_buds) list = r.array<int>();
  st.cycle = r.value<double>();
  st.mature_at = r.value<double>();
  st.top = r.value<int>();
  st.heading = r.value<Vec>();
  st.around = r.value<double>();
  return out;
}

}  // namespace keel
