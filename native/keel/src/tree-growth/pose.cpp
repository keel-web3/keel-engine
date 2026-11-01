// Tree-growth's moments: cycleAt, grand trees, treeFrame, bendFrame, the year, sectors and each kind's ornaments, and the parts table.
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

#include "grow_detail.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/tree_growth.hpp"

namespace keel {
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
using tree::smooth;
using tree::Vec;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kSprout = 0.32, kYouth = 3.2, kSteadyGrowth = 0.42;
constexpr double kFallCycles = 0.08, kLogRadius = 0.09, kIsland = 3.4, kLimp = 0.68, kLimpPitch = -0.22, kLimpCrook = 0.3, kLimpTwig = 0.05;
constexpr double kMostTurn = 0.3, kTwig = 0.02, kMostSag = 0.25, kMostSagShare = 0.25;

double grown_share(double u, double quick) {
  const double q = quick * kYouth;
  const double curve = jsmath::pow((1 - jsmath::exp(-q * u)) / (1 - jsmath::exp(-q)), 1.25);
  return curve * (1 - kSteadyGrowth) + u * kSteadyGrowth;
}

std::vector<float> natural_sizes(const TreeModel& model) {
  const int cycles = static_cast<int>(model.cycles);
  std::vector<float> sizes(static_cast<std::size_t>((cycles + 1) * 2), 0.0F);
  for (int node = 0; node < model.count; node += 1) {
    const int from = static_cast<int>(js::max(0, std::ceil(at(model.birth, node) + at(model.span, node))));
    const double tall = at(model.y, node), wide = dhypot(at(model.x, node), at(model.z, node));
    for (int whole = from; whole <= cycles; whole += 1) {
      const auto i = static_cast<std::size_t>(whole * 2);
      sizes[i] = static_cast<float>(js::max(sizes[i], tall));
      sizes[i + 1] = static_cast<float>(js::max(sizes[i + 1], wide));
    }
  }
  return sizes;
}

std::array<double, 2> natural_size(const TreeModel& model, const std::vector<float>& sizes, double cycle) {
  const double low = js::max(0, js::min(model.cycles, std::floor(cycle)));
  const double high = js::min(model.cycles, low + 1);
  const double blend = clamp01(cycle - low);
  std::array<double, 2> out{};
  for (int axis = 0; axis < 2; axis += 1) {
    const double a = at(sizes, static_cast<int>(low) * 2 + axis), b = at(sizes, static_cast<int>(high) * 2 + axis);
    out[static_cast<std::size_t>(axis)] = a + (b - a) * blend;
  }
  return out;
}

double life_at(const TreeModel& model, double cycle) {
  double low = 0, high = 1;
  for (int step = 0; step < 32; step += 1) {
    const double middle = (low + high) / 2;
    if (cycle_at(model, middle, 1) < cycle) low = middle;
    else high = middle;
  }
  return (low + high) / 2;
}

void growth_pass(const TreeModel& model, double cycle, TreeFrame& frame) {
  for (int node = model.count - 1; node >= 0; node -= 1) {
    const auto i = static_cast<std::size_t>(node);
    const double grow = clamp01((cycle - at(model.birth, node)) / js::max(at(model.span, node), 1e-3));
    frame.grow[i] = static_cast<float>(grow);
    const double tips = js::max(grow, frame.tips[i]);
    frame.tips[i] = static_cast<float>(tips);
    const int parent = model.parent[i];
    if (parent >= 0 && grow > 0) {
      float& up = frame.tips[static_cast<std::size_t>(parent)];
      up = static_cast<float>(static_cast<double>(up) + tips);
    }
  }
  const double radius_tip = model.species.radius_tip, pipe = model.species.pipe;
  for (int node = 0; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    const double grow = frame.grow[i];
    frame.radius[i] = grow <= 0 ? 0.0F : static_cast<float>(radius_tip * jsmath::pow(frame.tips[i], 1 / pipe) * (0.45 + 0.55 * grow));
  }
  if (model.species.palm) {
    const double girth = model.species.palm->trunk * (0.35 + 0.65 * ramp(cycle, 1, 8));
    for (int node = 0; node < model.count; node += 1) {
      const auto i = static_cast<std::size_t>(node);
      if (model.order[i] != 0 || frame.grow[i] <= 0) continue;
      frame.radius[i] = static_cast<float>(girth * (node < 3 ? 1.35 - node * 0.1 : 1));
    }
  }
}

void life_pass(const TreeModel& model, double cycle, TreeFrame& frame, std::vector<int>& shed_root) {
  for (int node = 0; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    const int parent = model.parent[i];
    const double own_dead = clamp01((cycle - at(model.dead_at, node)) / 1.2);
    frame.dead[i] = static_cast<float>(parent >= 0 ? js::max(own_dead, at(frame.dead, parent)) : own_dead);
    const int inherited = parent >= 0 ? shed_root[static_cast<std::size_t>(parent)] : -1;
    shed_root[i] = inherited >= 0 ? inherited : cycle >= at(model.shed_at, node) ? node : -1;
    const int root = shed_root[i];
    const double since = root >= 0 ? cycle - at(model.shed_at, root) : -1;
    frame.fall[i] = static_cast<float>(since < 0 ? 0 : clamp01(since / kFallCycles));
    const bool small = root >= 0 && at(frame.radius, root) < kLogRadius;
    frame.rot[i] = static_cast<float>(since < 0 ? 0 : small ? clamp01(since / kFallCycles) : ramp(since, 1.4, 2.8));
  }
}

struct FallPose {
  Vec pivot, axis;
  double angle = 0;
  Vec drop;
};

Vec rest_at(const TreeModel& model, int node, const Grandeur& size) { return {at(model.x, node) * size.out, at(model.y, node) * size.up, at(model.z, node) * size.out}; }

FallPose fall_pose(const TreeModel& model, int root, double ground, TreeRandom random, const Grandeur& size) {
  const int parent = model.parent[static_cast<std::size_t>(root)];
  const Vec pivot = rest_at(model, parent, size);
  const Vec tip = rest_at(model, root, size);
  const Vec heading = normalize(add(tip, pivot, -1));
  const double rx = random() - 0.5, rz = random() - 0.5;
  const Vec out = normalize({heading.x + pivot.x * 0.3, 0, heading.z + pivot.z * 0.3}, normalize({rx, 0, rz}, {1, 0, 0}));
  const Vec axis = normalize(cross(heading, out), perpendicular(heading));
  const double angle = jsmath::acos(js::max(-1, js::min(1, heading.x * out.x + heading.y * out.y + heading.z * out.z)));
  const Vec rest{pivot.x + out.x * 0.6, ground + 0.06, pivot.z + out.z * 0.6};
  return {pivot, axis, angle, add(rest, pivot, -1)};
}

Vec fallen(const Vec& point, const FallPose& pose, double progress, double ground) {
  const double eased = progress * progress;
  const Vec swung = add(pose.pivot, rotate(add(point, pose.pivot, -1), pose.axis, pose.angle * eased));
  const Vec moved = add(swung, pose.drop, eased * eased);
  const double reach = dhypot(moved.x, moved.z);
  const double keep = reach > kIsland ? (kIsland + (reach - kIsland) * 0.25) / reach : 1;
  const double pull = 1 + (keep - 1) * eased;
  const double high = js::max(0, moved.y - ground - 0.04);
  return {moved.x * pull, ground + 0.04 + high + (js::min(0.12, high * 0.05) - high) * eased, moved.z * pull};
}

Vec limp(const Vec& piece, double dead, const Vec& outward, double stray, int order) {
  const double flat = dhypot(piece.x, piece.z);
  const double pitch = jsmath::atan2(piece.y, flat);
  const double rest = kLimpPitch + (stray - 0.5) * 2 * kLimpCrook - order * kLimpTwig;
  if (pitch <= rest) return piece;
  const double sunk = pitch + (rest - pitch) * kLimp * smooth(dead);
  const Vec heading = flat > 1e-6 ? Vec{piece.x / flat, 0, piece.z / flat} : normalize({outward.x, 0, outward.z}, {1, 0, 0});
  const double along = length_of(piece);
  return {heading.x * jsmath::cos(sunk) * along, jsmath::sin(sunk) * along, heading.z * jsmath::cos(sunk) * along};
}

void pose_pass(const TreeModel& model, TreeFrame& frame, const std::vector<int>& shed_root, double ground, const Grandeur& size) {
  std::map<int, FallPose> poses;
  std::vector<double> held(static_cast<std::size_t>(model.count) * 3, 0);
  for (int node = 0; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    const int parent = model.parent[i];
    const auto up = static_cast<std::size_t>(parent);
    const Vec rest_base = parent >= 0 ? rest_at(model, parent, size) : Vec{};
    const Vec rest_end = add(rest_base, add(rest_at(model, node, size), rest_base, -1), frame.grow[i]);
    const int root = shed_root[i];
    Vec base = parent >= 0 ? Vec{frame.x[up], frame.y[up], frame.z[up]} : Vec{};
    const double dead = model.order[i] > 0 ? static_cast<double>(frame.dead[i]) : 0;
    const Vec held_base = parent >= 0 && dead > 0 ? Vec{held[up * 3], held[up * 3 + 1], held[up * 3 + 2]} : rest_base;
    Vec held_end = rest_end;
    if (dead > 0) {
      TreeRandom stray(model.seed ^ static_cast<std::uint32_t>(node * 31 + 7));
      held_end = add(held_base, limp(add(rest_end, rest_base, -1), dead, rest_base, stray(), model.order[i]));
      held_end.y = js::max(held_end.y, ground + 0.04);
    }
    held[i * 3] = held_end.x;
    held[i * 3 + 1] = held_end.y;
    held[i * 3 + 2] = held_end.z;
    Vec end = held_end;
    if (root >= 0) {
      auto found = poses.find(root);
      if (found == poses.end()) found = poses.emplace(root, fall_pose(model, root, ground, TreeRandom(model.seed ^ static_cast<std::uint32_t>(root)), size)).first;
      const FallPose& pose = found->second;
      const double progress = frame.fall[i];
      end = fallen(add(rest_end, add(held_end, rest_end, -1), 1 - progress), pose, progress, ground);
      if (root == node) base = fallen(add(rest_base, add(held_base, rest_base, -1), 1 - progress), pose, progress, ground);
    }
    frame.x[i] = static_cast<float>(end.x);
    frame.y[i] = static_cast<float>(end.y);
    frame.z[i] = static_cast<float>(end.z);
    frame.base_x[i] = static_cast<float>(base.x);
    frame.base_y[i] = static_cast<float>(base.y);
    frame.base_z[i] = static_cast<float>(base.z);
  }
}

double horizontal(const TreeFrame& frame, double ax, double az, int node) { return dhypot(at(frame.x, node) - ax, at(frame.z, node) - az); }
double piece_length(const TreeFrame& frame, int node) { return dhypot(at(frame.x, node) - at(frame.base_x, node), at(frame.y, node) - at(frame.base_y, node), at(frame.z, node) - at(frame.base_z, node)); }

std::vector<int> limb_chain(const TreeModel& model, int node) {
  std::vector<int> chain;
  for (int up = node; up > 0 && at(model.order, up) > 0; up = model.parent[static_cast<std::size_t>(up)]) chain.push_back(up);
  std::reverse(chain.begin(), chain.end());
  return chain;
}

std::vector<double> limb_drops(const TreeFrame& frame, const std::vector<int>& chain, const LimbLoad& load, double sag) {
  const double lx = at(frame.x, load.node), lz = at(frame.z, load.node);
  std::vector<double> turns;
  for (const int node : chain) {
    const double lever = dhypot(lx - at(frame.base_x, node), lz - at(frame.base_z, node));
    const double radius = js::max(at(frame.radius, node), 0.006);
    const double give = js::min(1, jsmath::pow(kTwig / radius, 2));
    turns.push_back(js::min((sag * jsmath::pow(std::fabs(load.weight), 0.5) * lever * piece_length(frame, node) * give) / jsmath::pow(radius, 4), kMostTurn));
  }
  std::vector<double> out;
  for (std::size_t i = 0; i < chain.size(); i += 1) {
    double sum = 0;
    for (std::size_t j = 0; j <= i; j += 1) sum += turns[j] * horizontal(frame, at(frame.base_x, chain[j]), at(frame.base_z, chain[j]), chain[i]);
    out.push_back(sum);
  }
  return out;
}

void load_drop(const TreeModel& model, const TreeFrame& frame, const LimbLoad& load, std::vector<float>& drop, double sag) {
  const std::vector<int> chain = limb_chain(model, load.node);
  if (chain.empty()) return;
  const std::vector<double> drops = limb_drops(frame, chain, load, sag);
  double reach = 0;
  for (const int node : chain) reach += horizontal(frame, at(frame.base_x, node), at(frame.base_z, node), node);
  const double deepest = drops.back();
  const double cap = js::min(kMostSag, reach * kMostSagShare + 0.02);
  const double sign = load.weight > 0 ? 1 : load.weight < 0 ? -1 : load.weight;
  const double scale = (deepest > cap ? cap / deepest : 1) * sign;
  std::vector<float> own(static_cast<std::size_t>(model.count), std::numeric_limits<float>::quiet_NaN());
  for (std::size_t i = 0; i < chain.size(); i += 1) own[static_cast<std::size_t>(chain[i])] = static_cast<float>(drops[i] * scale);
  own[0] = 0;
  for (int node = 1; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    if (std::isnan(own[i])) own[i] = own[static_cast<std::size_t>(model.parent[i])];
    drop[i] = static_cast<float>(static_cast<double>(drop[i]) + static_cast<double>(own[i]));
  }
}

struct Ornament {
  double open = 0, fallen = 0;
};
Ornament ornament_year(const std::optional<OrnamentSpec>& spec, double spring, double autumn) {
  if (!spec) return {};
  const double t = spec->window[0] < 200 ? spring : autumn;
  return {smooth(ramp(t, spec->window[0], spec->window[1])), ramp(t, spec->window[2], spec->window[3])};
}

YearState leaf_year(const Species& species, double spring, double autumn) {
  const PhenologySpec& spec = species.phenology;
  const double leaf = smooth(ramp(spring, spec.leaf[0], spec.leaf[1]));
  const double color = smooth(ramp(autumn, spec.color[0], spec.color[1]));
  const double drop = spec.drop_max * ramp(autumn, spec.drop[0], spec.drop[1]);
  const double last_year = (1 - ramp(spring, 60, 104)) * 0.35 * spec.drop_max;
  const double flush = 1 - ramp(spring, spec.flush[0], spec.flush[1]);
  const bool gone = autumn >= spec.drop[1];
  YearState out;
  if (spec.drop_max >= 1 && (gone || spring < spec.leaf[0])) {
    const double held = spec.marcescent;
    out.litter = gone ? spec.drop_max * (1 - 0.65 * ramp(autumn, spec.drop[1], 425)) : last_year;
    out.leaf = held > 0 ? 1 : 0;
    out.color = held > 0 ? 1 : 0;
    out.drop = held > 0 ? 1 - held : 0;
    out.flush = 0;
    out.withered = held > 0;
    out.dormant = true;
    return out;
  }
  out.leaf = leaf;
  out.color = color;
  out.drop = drop;
  out.litter = autumn >= spec.drop[0] ? drop : last_year;
  out.flush = spring >= spec.flush[0] - 6 ? flush : 0;
  out.withered = false;
  out.dormant = leaf <= 0;
  return out;
}

double shift_of(std::string_view climate, const std::map<std::string_view, double>& table) {
  const auto found = table.find(climate);
  return found == table.end() ? 0 : found->second;
}

bool is_below(const TreeModel& model, int node, int limb) {
  for (int up = at(model.parent, node) ; up >= 0; up = model.parent[static_cast<std::size_t>(up)])
    if (up == limb) return true;
  return false;
}

}  // namespace

double cycle_at(const TreeModel& model, double age_years, double lifespan_years) {
  const double life = clamp01(age_years / js::max(lifespan_years, 1e-6));
  const Pace pace = pace_of(model.species.id);
  if (life < pace.old) return kSprout + (model.mature_at - kSprout) * grown_share(life / pace.old, pace.quick);
  return model.mature_at + (model.cycles - model.mature_at) * jsmath::pow((life - pace.old) / (1 - pace.old), 1.5);
}

Grandeur grand_at(const TreeModel& model, double cycle, double grand) {
  const double reach = js::max(0, grand);
  const double share = jsmath::pow(clamp01((life_at(model, cycle) - 0.04) / 0.96), 0.75);
  const Grand measure = grand_of(model.species.id);
  const double prime = js::min(cycle, model.mature_at);
  const std::vector<float> sizes = natural_sizes(model);
  const auto [tall, wide] = natural_size(model, sizes, cycle);
  const auto [prime_tall, prime_wide] = natural_size(model, sizes, prime);
  const double up = (1 + (measure.up - 1) * reach * share) * (reach > 0 && tall > 0 ? prime_tall / tall : 1);
  const double out = (1 + (measure.out - 1) * reach * share) * (reach > 0 && wide > 0 ? prime_wide / wide : 1);
  return {up, out, jsmath::pow(up * out, 0.6)};
}

TreeFrame tree_frame(const TreeModel& model, double cycle, const FrameOptions& options) {
  const auto count = static_cast<std::size_t>(model.count);
  const double at01 = js::min(js::max(cycle, 0), model.cycles);
  TreeFrame frame;
  frame.cycle = at01;
  for (std::vector<float>* a : {&frame.grow, &frame.radius, &frame.dead, &frame.fall, &frame.rot, &frame.tips, &frame.x, &frame.y, &frame.z, &frame.base_x, &frame.base_y, &frame.base_z}) a->assign(count, 0.0F);
  std::vector<int> shed_root(count, -1);
  const Grandeur size = options.grand ? grand_at(model, at01, *options.grand) : Grandeur{};
  growth_pass(model, at01, frame);
  if (size.girth != 1)
    for (std::size_t i = 0; i < count; i += 1) frame.radius[i] = static_cast<float>(static_cast<double>(frame.radius[i]) * size.girth);
  life_pass(model, at01, frame, shed_root);
  pose_pass(model, frame, shed_root, options.ground, size);
  int visible = 0;
  double height = 0;
  for (std::size_t i = 0; i < count; i += 1) {
    if (frame.grow[i] <= 0 || frame.rot[i] >= 1) continue;
    visible += 1;
    if (frame.fall[i] == 0) height = js::max(height, frame.y[i]);
  }
  frame.visible = visible;
  frame.height = height;
  frame.scale = std::sqrt(size.up * size.out);
  return frame;
}

TreeFrame bend_frame(const TreeModel& model, const TreeFrame& frame, std::span<const LimbLoad> loads, double sag) {
  TreeFrame target = frame;
  if (loads.empty()) return target;
  std::vector<float> drop(static_cast<std::size_t>(model.count), 0.0F);
  for (const LimbLoad& load : loads)
    if (load.weight != 0 && load.node > 0 && load.node < model.count) load_drop(model, frame, load, drop, sag);
  for (int node = 0; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    target.y[i] = static_cast<float>(static_cast<double>(frame.y[i]) - static_cast<double>(drop[i]));
    const int parent = model.parent[i];
    target.base_y[i] = static_cast<float>(static_cast<double>(frame.base_y[i]) - (parent >= 0 ? static_cast<double>(drop[static_cast<std::size_t>(parent)]) : 0));
  }
  return target;
}

YearState year_state(const YearInput& input) {
  const Species& species = species_of(input.species);
  const PhenologySpec& spec = species.phenology;
  const double day = input.hemisphere == "south" ? std::fmod(input.day + 182, 365) : input.day;
  const double t = std::fmod(day - 60 + 365, 365) + 60;
  const std::uint32_t mixed = to_u32(input.year * 2654435761.0) ^ to_u32(spec.leaf[0]);
  const double jitter = (TreeRandom(mixed)() - 0.5) * 8;
  static const std::map<std::string_view, double> kSpring{{"alpine", 14}, {"maritime", -5}, {"monsoon", -6}, {"desert", -10}, {"highland", 0}, {"temperate", 0}};
  static const std::map<std::string_view, double> kAutumn{{"alpine", -14}, {"maritime", 10}, {"monsoon", 6}, {"desert", 4}, {"highland", 0}, {"temperate", 0}};
  const double spring = t - shift_of(input.climate, kSpring) - jitter;
  const double autumn = t - shift_of(input.climate, kAutumn) - jitter * 0.5;
  const Ornament flower = ornament_year(species.flower, spring, autumn), fruit = ornament_year(species.fruit, spring, autumn);
  YearState state = leaf_year(species, spring, autumn);
  state.bloom = flower.open;
  state.petals = flower.fallen;
  state.fruit = fruit.open;
  state.fruit_drop = fruit.fallen;
  if (spec.drop_max < 1) {
    state.leaf = 1;
    state.dormant = false;
  }
  if (input.hemisphere == "equatorial") {
    state.leaf = js::max(state.leaf, 0.85);
    state.color *= 0.35;
    state.drop *= 0.3;
    state.litter *= 0.3;
    state.withered = false;
    state.dormant = false;
  }
  return state;
}

// ---------------------------------------------------------------- sectors

std::vector<std::uint8_t> sectors(const TreeModel& model, std::span<const double> shares, std::optional<std::uint32_t> seed_in) {
  const auto count = static_cast<std::size_t>(model.count);
  std::vector<std::uint8_t> strain(count, 0);
  if (shares.size() <= 1) return strain;
  const std::uint32_t seed = seed_in.value_or(model.seed);
  const int kinds = static_cast<int>(shares.size());
  const auto& order = model.order;
  std::vector<double> carried(count, 0);
  for (int index = 0; index < model.leaves.count; index += 1) {
    const int node = model.leaves.node[static_cast<std::size_t>(index)];
    const double held = js::max(0, js::min(at(model.dead_at, node), model.cycles) - at(model.birth, node)) / model.cycles;
    carried[static_cast<std::size_t>(node)] += held;
  }
  for (int node = model.count - 1; node > 0; node -= 1) {
    const int parent = model.parent[static_cast<std::size_t>(node)];
    if (parent >= 0) carried[static_cast<std::size_t>(parent)] += carried[static_cast<std::size_t>(node)];
  }
  std::vector<int> main;
  for (int node = 0; node < model.count; node += 1) {
    const int parent = model.parent[static_cast<std::size_t>(node)];
    if (at(order, node) > 0 && (parent < 0 || at(order, parent) == 0) && at(carried, node) > 0) main.push_back(node);
  }
  std::vector<int> lasting;
  for (const int node : main)
    if (js::min(at(model.dead_at, node), model.cycles) - at(model.birth, node) >= model.cycles * 0.25) lasting.push_back(node);
  std::vector<int> limbs = static_cast<int>(lasting.size()) >= kinds ? lasting : main;
  TreeRandom random(seed ^ 0x5ec7U);
  for (int index = static_cast<int>(limbs.size()) - 1; index > 0; index -= 1) {
    const int other = static_cast<int>(std::floor(random() * (index + 1)));
    std::swap(limbs[static_cast<std::size_t>(index)], limbs[static_cast<std::size_t>(other)]);
  }
  std::stable_sort(limbs.begin(), limbs.end(), [&](int a, int b) { return jsmath::round(at(model.birth, a) * 2) < jsmath::round(at(model.birth, b) * 2); });
  double sum = 0;
  for (const double share : shares) sum += js::max(0, share);
  if (sum == 0 || std::isnan(sum)) sum = 1;
  std::vector<double> want, have(shares.size(), 0);
  for (const double share : shares) want.push_back(js::max(0, share) / sum);
  std::map<int, int> owner;
  double walked = 0;
  for (const int limb : limbs) {
    walked += at(carried, limb);
    int pick = 0;
    double behind = -kInf;
    for (int index = 0; index < kinds; index += 1) {
      const auto k = static_cast<std::size_t>(index);
      const double short_by = want[k] * walked - have[k];
      if (want[k] > 0 && short_by > behind) {
        behind = short_by;
        pick = index;
      }
    }
    owner[limb] = pick;
    have[static_cast<std::size_t>(pick)] += at(carried, limb);
  }
  for (int index = 1; index < kinds; index += 1) {
    const auto k = static_cast<std::size_t>(index);
    if (want[k] <= 0 || have[k] > 0) continue;
    int small = -1;
    for (const int limb : limbs)
      if (owner[limb] == 0 && (small < 0 || at(carried, limb) < at(carried, small))) small = limb;
    if (small >= 0) {
      owner[small] = index;
      have[k] = at(carried, small);
    }
  }
  for (int node = 0; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    const int parent = model.parent[i];
    const auto found = owner.find(node);
    strain[i] = found != owner.end() ? static_cast<std::uint8_t>(found->second) : parent >= 0 ? strain[static_cast<std::size_t>(parent)] : 0;
  }
  const auto prime = [&](int node) {
    double n = 0;
    for (const double t : {0.35, 0.5, 0.65})
      if (at(model.birth, node) <= model.cycles * t && at(model.dead_at, node) > model.cycles * t) n += 1;
    return n;
  };
  std::vector<double> alive(count, 0);
  for (int index = 0; index < model.leaves.count; index += 1) {
    const int node = model.leaves.node[static_cast<std::size_t>(index)];
    alive[static_cast<std::size_t>(node)] += prime(node);
  }
  for (int node = model.count - 1; node > 0; node -= 1) {
    const int parent = model.parent[static_cast<std::size_t>(node)];
    if (parent >= 0) alive[static_cast<std::size_t>(parent)] += alive[static_cast<std::size_t>(node)];
  }
  std::vector<double> now(shares.size(), 0);
  for (int index = 0; index < model.leaves.count; index += 1) {
    const int node = model.leaves.node[static_cast<std::size_t>(index)];
    const auto s = strain[static_cast<std::size_t>(node)];
    if (s < now.size()) now[s] += prime(node);
  }
  double total = 0;
  for (const double n : now) total += n;
  std::set<int> taken;
  const auto taken_above = [&](int node) {
    for (int up = model.parent[static_cast<std::size_t>(node)]; up >= 0; up = model.parent[static_cast<std::size_t>(up)])
      if (taken.count(up) != 0) return true;
    return false;
  };
  std::vector<int> needy;
  for (int index = 0; index < kinds; index += 1) needy.push_back(index);
  std::stable_sort(needy.begin(), needy.end(), [&](int a, int b) {
    const auto ka = static_cast<std::size_t>(a), kb = static_cast<std::size_t>(b);
    return (want[kb] * total - now[kb]) - (want[ka] * total - now[ka]) < 0;
  });
  for (const int index : needy) {
    const auto k = static_cast<std::size_t>(index);
    double short_by = want[k] * total - now[k];
    if (short_by <= total * 0.03) continue;
    std::vector<int> side;
    for (int node = 0; node < model.count; node += 1) {
      const int parent = model.parent[static_cast<std::size_t>(node)];
      if (parent < 0 || at(order, parent) == 0 || at(order, node) <= at(order, parent) || strain[static_cast<std::size_t>(node)] == index || at(alive, node) <= 0) continue;
      side.push_back(node);
    }
    std::stable_sort(side.begin(), side.end(), [&](int a, int b) { return at(alive, b) - at(alive, a) < 0; });
    for (const int node : side) {
      if (short_by <= total * 0.03) break;
      const auto from = strain[static_cast<std::size_t>(node)];
      const double load = at(alive, node);
      const double spare = now[from] - want[from] * total;
      if (from == index || load > short_by * 1.25 || load > spare || taken_above(node)) continue;
      taken.insert(node);
      now[from] -= load;
      now[k] += load;
      short_by -= load;
      for (int child = node; child < model.count; child += 1)
        if (child == node || is_below(model, child, node)) strain[static_cast<std::size_t>(child)] = static_cast<std::uint8_t>(index);
    }
  }
  return strain;
}

KindOrnaments kind_ornaments(const TreeModel& model, std::string_view species, std::span<const std::uint8_t> kinds_in, int kind) {
  const std::vector<std::uint8_t> kinds(kinds_in.begin(), kinds_in.end());
  const Species& own = species_of(species);
  double top = 0;
  for (const float y : model.y) top = js::max(top, y);
  const auto heading = [&](int node) -> Vec {
    const int parent = model.parent[static_cast<std::size_t>(node)];
    return parent < 0 ? Vec{0, 1, 0} : normalize({at(model.x, node) - at(model.x, parent), at(model.y, node) - at(model.y, parent), at(model.z, node) - at(model.z, parent)});
  };
  const auto grow = [&](const std::optional<OrnamentSpec>& spec, double spread, std::uint32_t salt) -> std::optional<KindOrnament> {
    if (!spec) return std::nullopt;
    const double floor = spec->above * top;
    tree::SlotSource source{model.count, false, heading};
    KindOrnament out{*spec, tree::leaf_slots(source, spec->per_node, spread, 0, model.seed ^ salt ^ to_u32(kind * 40503.0), [&](int node) { return at(kinds, node) == kind && at(model.order, node) > 0 && at(model.y, node) >= floor; })};
    if (out.slots.count == 0) return std::nullopt;
    return out;
  };
  return {grow(own.flower, own.leaf_spread * 0.8, 0xb105U), grow(own.fruit, own.leaf_spread * 0.7, 0xf2017U)};
}

// ---------------------------------------------------------------- parts

std::vector<int> node_parts(const TreeModel& model) {
  std::vector<int> part(static_cast<std::size_t>(model.count), 0);
  for (int node = 1; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    const int parent = model.parent[i];
    if (parent < 0) continue;
    part[i] = model.order[i] > model.order[static_cast<std::size_t>(parent)] ? node : part[static_cast<std::size_t>(parent)];
  }
  return part;
}

std::vector<int> limb_nodes(const TreeModel& model, int base) {
  std::vector<char> inside(static_cast<std::size_t>(model.count), 0);
  std::vector<int> nodes;
  if (base < 0 || base >= model.count) return nodes;
  inside[static_cast<std::size_t>(base)] = 1;
  nodes.push_back(base);
  for (int node = base + 1; node < model.count; node += 1) {
    const int parent = model.parent[static_cast<std::size_t>(node)];
    if (parent >= 0 && inside[static_cast<std::size_t>(parent)] != 0) {
      inside[static_cast<std::size_t>(node)] = 1;
      nodes.push_back(node);
    }
  }
  return nodes;
}

std::vector<TreePart> tree_parts(const TreeModel& model, bool slots) {
  const std::vector<int> part = node_parts(model);
  std::map<int, std::string> paths;
  std::map<int, int> sizes;
  for (const int p : part) sizes[p] += 1;
  std::vector<TreePart> out;
  const std::string limb_name = model.species.palm ? "frond" : "limb";
  paths[0] = "trunk";
  out.push_back({"trunk", "trunk", 0, 0, sizes[0]});
  for (int node = 1; node < model.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    if (part[i] != node) continue;
    const int up = part[static_cast<std::size_t>(model.parent[i])];
    const bool limb = up == 0;
    const std::string kind = limb ? limb_name : "branch";
    const std::string path = (limb ? "" : paths[up] + ".") + kind + "[" + std::to_string(node) + "]";
    paths[node] = path;
    out.push_back({path, kind, node, node, sizes[node]});
  }
  if (slots) {
    const auto list = [&](const LeafSlots& s, const char* kind) {
      for (int index = 0; index < s.count; index += 1) {
        const int node = s.node[static_cast<std::size_t>(index)];
        out.push_back({paths[part[static_cast<std::size_t>(node)]] + "." + kind + "[" + std::to_string(index) + "]", kind, index, node, 1});
      }
    };
    list(model.leaves, "leaf");
    list(model.blossoms, "blossom");
    list(model.fruit, "fruit");
  }
  for (std::size_t index = 0; index < model.roots.size(); index += 1) out.push_back({"root[" + std::to_string(index) + "]", "root", static_cast<int>(index), -1, 0});
  return out;
}

TreeLimb cut_limb(const TreeModel& model, int base) {
  TreeLimb limb;
  limb.base = base;
  limb.nodes = limb_nodes(model, base);
  std::vector<char> inside(static_cast<std::size_t>(model.count), 0);
  for (const int node : limb.nodes) {
    const auto i = static_cast<std::size_t>(node);
    inside[i] = 1;
    limb.parent.push_back(model.parent[i]);
    limb.x.push_back(model.x[i]);
    limb.y.push_back(model.y[i]);
    limb.z.push_back(model.z[i]);
    limb.order.push_back(model.order[i]);
    limb.birth.push_back(model.birth[i]);
    limb.span.push_back(model.span[i]);
    limb.dead_at.push_back(model.dead_at[i]);
    limb.shed_at.push_back(model.shed_at[i]);
    limb.phase.push_back(model.phase[i]);
  }
  const auto cut = [&](const LeafSlots& from, LeafSlots& to, std::vector<int>& ids) {
    for (int index = 0; index < from.count; index += 1) {
      const auto i = static_cast<std::size_t>(index);
      if (inside[static_cast<std::size_t>(from.node[i])] == 0) continue;
      ids.push_back(index);
      to.node.push_back(from.node[i]);
      to.dx.push_back(from.dx[i]);
      to.dy.push_back(from.dy[i]);
      to.dz.push_back(from.dz[i]);
      to.rank.push_back(from.rank[i]);
      to.size.push_back(from.size[i]);
      to.tone.push_back(from.tone[i]);
      to.count += 1;
    }
  };
  cut(model.leaves, limb.leaves, limb.leaf_slots);
  cut(model.blossoms, limb.blossoms, limb.blossom_slots);
  cut(model.fruit, limb.fruit, limb.fruit_slots);
  return limb;
}

TreeLimb tree_limb(const GrowInput& input, int base) { return cut_limb(*shared_tree(input), base); }

}  // namespace keel
