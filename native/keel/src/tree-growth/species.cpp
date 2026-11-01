// species.ts of tree-growth: the tables, written out by a script from the TS's own numbers, and how a hybrid blends them.
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/tree_growth.hpp"

namespace keel {
namespace {

constexpr double kOpen = std::numeric_limits<double>::infinity();
/** Past this many internodes a leader's ceiling never comes into play, so an unbounded one blends as this. */
constexpr double kOpenCeiling = 60;

std::vector<Species> make_table() {
  std::vector<Species> table;
  table.push_back({"cherry", 26, 8.6, 0.5, 2.1, 3, 3, 44, 137.5, 0, 1, 0.4, 0.45, 0.12, 0.03, 0.12, 0.32, 0, 0.52, 0, kOpen, 0.2, 4, 0.34, 0,
    OrnamentSpec{"blossom", false, 3, {86, 97, 101, 116}, 4, 0},
    OrnamentSpec{"cherry", false, 2, {130, 156, 166, 188}, 5, 0},
    false, std::nullopt, 0.025, 2.75,
    PhenologySpec{{100, 130}, {258, 294}, {280, 318}, 1, {104, 160}, 0}});
  table.push_back({"oak", 30, 10.2, 0.46, 2.2, 3, 3, 56, 137.5, 0, 0.9, 0.45, 0.32, 0.02, 0.02, 0.28, 0.28, 0, 0.5, 0, kOpen, 0.18, 4, 0.36, 0,
    OrnamentSpec{"catkin", true, 2, {108, 120, 130, 146}, 7, 0},
    OrnamentSpec{"acorn", true, 1, {190, 250, 268, 300}, 9, 0},
    false, std::nullopt, 0.027, 2.65,
    PhenologySpec{{112, 146}, {268, 304}, {290, 334}, 1, {104, 160}, 0.22}});
  table.push_back({"pine", 28, 11.2, 0.7, 2.1, 3, 2, 66, 137.5, 4, 1, 0.3, 1.1, 0.06, 0, 0.38, 0.3, 0.28, 0.52, 0, kOpen, 0.18, 3, 0.3, 0,
    OrnamentSpec{"candle", true, 1, {112, 134, 158, 176}, 2, 0},
    OrnamentSpec{"cone", false, 1, {140, 250, 330, 420}, 6, 0},
    true, std::nullopt, 0.023, 2.85,
    PhenologySpec{{60, 61}, {262, 300}, {270, 310}, 0.14, {126, 176}, 0}});
  table.push_back({"birch", 26, 9.6, 0.62, 2, 3, 3, 40, 137.5, 0, 1.1, 0.32, 0.7, 0.02, 0.14, 0.06, 0.36, 0, 0.4, 0, kOpen, 0.21, 4, 0.3, 0.3,
    OrnamentSpec{"catkin", true, 2, {88, 100, 112, 128}, 5, 0},
    std::nullopt,
    false, std::nullopt, 0.022, 2.85,
    PhenologySpec{{98, 124}, {246, 280}, {266, 302}, 1, {104, 160}, 0}});
  table.push_back({"willow", 24, 8.2, 0.45, 2.1, 3, 3, 50, 137.5, 0, 0.8, 0.16, 0.5, 0.3, 0.3, 0, 0.3, 0, 0.5, 0, kOpen, 0.09, 9, 0.28, 1.5,
    OrnamentSpec{"catkin", true, 2, {66, 78, 92, 106}, 3, 0},
    std::nullopt,
    false, std::nullopt, 0.023, 2.65,
    PhenologySpec{{84, 110}, {272, 302}, {290, 326}, 1, {104, 160}, 0}});
  table.push_back({"acacia", 22, 7.4, 0.4, 2.1, 3, 3, 48, 137.5, 0, 0.9, 0.3, 0.6, 0.26, 0, 0.5, 0.46, 0, 0.66, 0, 15, 0.18, 4, 0.34, 0,
    OrnamentSpec{"puff", true, 2, {268, 284, 298, 318}, 3, 0},
    OrnamentSpec{"pod", true, 1, {300, 334, 380, 420}, 4, 0},
    false, std::nullopt, 0.027, 2.55,
    PhenologySpec{{60, 61}, {236, 280}, {250, 296}, 0.42, {300, 340}, 0}});
  table.push_back({"palm", 30, 12.5, 1, 1, 1, 0, 0, 137.5, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0.3, 0, kOpen, 0, 24, 0.62, 0.4,
    OrnamentSpec{"spadix", false, 2, {100, 128, 150, 176}, 5, 0},
    OrnamentSpec{"coconut", false, 3, {60, 61, 400, 424}, 6, 0},
    true, PalmSpec{4, 17, 2.6, 0.24, 0.45}, 0.02, 2.5,
    PhenologySpec{{60, 61}, {300, 330}, {300, 340}, 0.08, {120, 170}, 0}});
  table.push_back({"spruce", 30, 10.4, 0.86, 2, 3, 2, 78, 137.5, 6, 1.1, 0.18, 1.6, -0.08, 0.12, 0.62, 0, 0, 0.34, 0.97, kOpen, 0.05, 3, 0.32, 0,
    OrnamentSpec{"candle", true, 1, {118, 136, 150, 166}, 3, 0},
    OrnamentSpec{"cone", false, 1, {150, 250, 320, 400}, 7, 0.7},
    true, std::nullopt, 0.022, 2.8,
    PhenologySpec{{60, 61}, {262, 300}, {270, 310}, 0.1, {130, 178}, 0}});
  table.push_back({"redwood", 34, 15, 0.9, 2.5, 3, 2, 82, 137.5, 0, 1.2, 0.16, 1.7, -0.22, -0.16, 0.3, 0.42, 0.4, 0.28, 0.7, kOpen, 0.16, 6, 0.24, 0,
    std::nullopt,
    OrnamentSpec{"cone", true, 1, {120, 230, 300, 380}, 8, 0},
    true, std::nullopt, 0.03, 1.85,
    PhenologySpec{{60, 61}, {262, 300}, {270, 310}, 0.12, {128, 176}, 0}});
  table.push_back({"maple", 28, 9.4, 0.48, 2.2, 3, 3, 42, 90, 0, 1, 0.4, 0.42, 0.14, 0.02, 0.1, 0.26, 0, 0.52, 0, kOpen, 0.2, 5, 0.36, 0,
    OrnamentSpec{"puff", true, 1, {76, 88, 98, 110}, 5, 0},
    OrnamentSpec{"samara", true, 2, {112, 170, 256, 300}, 6, 0},
    false, std::nullopt, 0.025, 2.7,
    PhenologySpec{{104, 134}, {250, 282}, {272, 308}, 1, {104, 160}, 0}});
  table.push_back({"jacaranda", 22, 8.4, 0.42, 2.1, 3, 3, 46, 137.5, 0, 0.9, 0.36, 0.5, 0.22, 0.06, 0.3, 0.36, 0, 0.6, 0, 18, 0.18, 5, 0.34, 0,
    OrnamentSpec{"blossom", true, 3, {104, 118, 138, 158}, 4, 0},
    OrnamentSpec{"pod", true, 1, {150, 210, 340, 410}, 5, 0},
    false, std::nullopt, 0.024, 2.6,
    PhenologySpec{{60, 61}, {326, 356}, {338, 376}, 0.6, {124, 164}, 0}});
  table.push_back({"baobab", 30, 8.2, 0.36, 2.2, 2, 2, 54, 137.5, 0, 0.9, 0.3, 0.6, 0.34, 0, 0.34, 0.6, 0, 0.46, 0, 13, 0.16, 3, 0.32, 0,
    OrnamentSpec{"bell", true, 1, {128, 142, 150, 166}, 6, 0},
    OrnamentSpec{"gourd", true, 1, {150, 230, 340, 420}, 8, 0},
    false, std::nullopt, 0.03, 2.05,
    PhenologySpec{{122, 150}, {252, 282}, {262, 296}, 1, {104, 160}, 0}});
  table.push_back({"apple", 26, 7, 0.44, 2.1, 3, 3, 52, 137.5, 0, 0.9, 0.4, 0.38, 0.06, 0.06, 0.22, 0.3, 0, 0.6, 0, kOpen, 0.2, 4, 0.34, 0,
    OrnamentSpec{"blossom", false, 3, {112, 122, 128, 142}, 4, 0},
    OrnamentSpec{"apple", false, 1, {150, 240, 262, 300}, 5, 0},
    false, std::nullopt, 0.026, 2.6,
    PhenologySpec{{108, 136}, {258, 294}, {280, 318}, 1, {104, 160}, 0}});
  table.push_back({"pear", 28, 9, 0.5, 2.2, 3, 3, 38, 137.5, 0, 1, 0.4, 0.5, 0.18, 0.02, 0.06, 0.26, 0, 0.46, 0, kOpen, 0.16, 4, 0.32, 0,
    OrnamentSpec{"blossom", false, 3, {88, 96, 104, 118}, 5, 0},
    OrnamentSpec{"pear", false, 1, {150, 230, 252, 280}, 6, 0},
    false, std::nullopt, 0.025, 2.7,
    PhenologySpec{{104, 132}, {270, 300}, {288, 322}, 1, {104, 160}, 0}});
  table.push_back({"peach", 20, 5.8, 0.38, 2.1, 3, 3, 50, 137.5, 0, 0.9, 0.4, 0.45, 0.24, 0.02, 0.2, 0.26, 0, 0.66, 0, 16, 0.2, 5, 0.3, 0,
    OrnamentSpec{"blossom", false, 2, {84, 94, 100, 112}, 3, 0},
    OrnamentSpec{"peach", true, 1, {150, 196, 230, 250}, 3, 0},
    false, std::nullopt, 0.024, 2.6,
    PhenologySpec{{100, 128}, {258, 294}, {280, 318}, 1, {104, 160}, 0}});
  table.push_back({"plum", 24, 6.8, 0.5, 2.1, 3, 3, 42, 137.5, 0, 1, 0.4, 0.5, 0.14, 0.04, 0.12, 0.3, 0, 0.5, 0, kOpen, 0.2, 4, 0.32, 0,
    OrnamentSpec{"blossom", false, 3, {80, 90, 95, 108}, 3, 0},
    OrnamentSpec{"plum", false, 2, {160, 208, 236, 258}, 4, 0},
    false, std::nullopt, 0.024, 2.7,
    PhenologySpec{{98, 128}, {258, 294}, {280, 318}, 1, {104, 160}, 0}});
  table.push_back({"orange", 26, 6.6, 0.42, 2.1, 3, 3, 46, 137.5, 0, 0.9, 0.36, 0.4, 0.1, 0.05, 0.1, 0.14, 0, 0.56, 0, kOpen, 0.08, 5, 0.32, 0,
    OrnamentSpec{"blossom", true, 2, {90, 104, 116, 132}, 4, 0},
    OrnamentSpec{"orange", true, 1, {160, 300, 400, 424}, 5, 0},
    true, std::nullopt, 0.024, 2.6,
    PhenologySpec{{60, 61}, {300, 330}, {300, 340}, 0.08, {110, 160}, 0}});
  table.push_back({"lemon", 24, 5.6, 0.4, 2.1, 3, 3, 50, 137.5, 0, 0.85, 0.38, 0.42, 0.16, 0.06, 0.12, 0.18, 0, 0.56, 0, kOpen, 0.12, 5, 0.3, 0,
    OrnamentSpec{"blossom", true, 2, {70, 84, 100, 120}, 3, 0},
    OrnamentSpec{"lemon", true, 1, {140, 240, 380, 422}, 4, 0},
    true, std::nullopt, 0.023, 2.6,
    PhenologySpec{{60, 61}, {300, 330}, {300, 340}, 0.08, {110, 160}, 0}});
  table.push_back({"fig", 24, 6.4, 0.36, 2.1, 3, 3, 54, 137.5, 0, 0.85, 0.36, 0.4, 0.2, 0, 0.3, 0.2, 0, 0.7, 0, 14, 0.18, 3, 0.46, 0,
    std::nullopt,
    OrnamentSpec{"fig", true, 2, {160, 206, 238, 260}, 3, 0},
    false, std::nullopt, 0.03, 2.4,
    PhenologySpec{{110, 140}, {268, 296}, {282, 316}, 1, {104, 160}, 0}});
  table.push_back({"mango", 30, 10, 0.45, 2.2, 3, 3, 48, 137.5, 0, 0.9, 0.38, 0.45, 0.08, 0.06, 0.14, 0.26, 0, 0.6, 0, kOpen, 0.1, 5, 0.36, 0.1,
    OrnamentSpec{"puff", true, 2, {64, 80, 92, 108}, 5, 0},
    OrnamentSpec{"mango", true, 1, {130, 176, 232, 254}, 6, 0},
    true, std::nullopt, 0.026, 2.55,
    PhenologySpec{{60, 61}, {300, 330}, {300, 340}, 0.08, {110, 160}, 0}});
  return table;
}

struct PaceRow {
  const char* id;
  Pace pace;
  Grand grand;
};
const PaceRow kRows[] = {
  {"cherry", Pace{0.3, 4.9, 0.9}, Grand{1.9, 2.4}},
  {"oak", Pace{0.55, 2.9, 0.94}, Grand{2.2, 3}},
  {"pine", Pace{0.45, 3.4, 0.925}, Grand{2.7, 1.5}},
  {"birch", Pace{0.28, 4.4, 0.875}, Grand{2.3, 1.7}},
  {"willow", Pace{0.22, 4.9, 0.875}, Grand{1.8, 2.8}},
  {"acacia", Pace{0.25, 4.4, 0.9}, Grand{1.6, 3.2}},
  {"palm", Pace{0.4, 3.1, 0.925}, Grand{2.5, 1.1}},
  {"spruce", Pace{0.5, 3.1, 0.93}, Grand{2.6, 1.5}},
  {"redwood", Pace{0.7, 2.3, 0.96}, Grand{3.2, 1.6}},
  {"maple", Pace{0.38, 3.6, 0.925}, Grand{2.1, 2.6}},
  {"jacaranda", Pace{0.28, 4.4, 0.9}, Grand{1.8, 2.8}},
  {"baobab", Pace{0.65, 2.1, 0.96}, Grand{1.8, 2.5}},
  {"apple", Pace{0.3, 3.9, 0.9}, Grand{1.8, 2.6}},
  {"pear", Pace{0.35, 3.6, 0.92}, Grand{2.3, 1.8}},
  {"peach", Pace{0.22, 4.6, 0.875}, Grand{1.6, 2.6}},
  {"plum", Pace{0.26, 4.2, 0.89}, Grand{1.9, 2.3}},
  {"orange", Pace{0.35, 3.6, 0.92}, Grand{1.8, 2.4}},
  {"lemon", Pace{0.3, 3.9, 0.9}, Grand{1.7, 2.2}},
  {"fig", Pace{0.25, 4.4, 0.9}, Grand{1.7, 2.8}},
  {"mango", Pace{0.45, 3.2, 0.93}, Grand{2.3, 2.8}}
};

const PaceRow& row_of(std::string_view id) {
  for (const PaceRow& row : kRows)
    if (id == row.id) return row;
  return kRows[0];
}

}  // namespace

const std::vector<Species>& species_table() {
  static const std::vector<Species> table = make_table();
  return table;
}

const Species& species_of(std::string_view id) {
  for (const Species& species : species_table())
    if (species.id == id) return species;
  return species_table()[0];
}

Pace pace_of(std::string_view id) { return row_of(id).pace; }
Grand grand_of(std::string_view id) { return row_of(id).grand; }

std::vector<std::pair<std::string, double>> mix_shares(const std::map<std::string, double>& mix) {
  std::vector<std::pair<std::string, double>> known;
  double total = 0;
  for (const auto& [id, weight] : mix) {
    if (weight > 0 && std::any_of(species_table().begin(), species_table().end(), [&](const Species& s) { return s.id == id; })) {
      known.emplace_back(id, weight);
      total += weight;
    }
  }
  if (total <= 0) return {{"cherry", 1.0}};
  for (auto& entry : known) entry.second /= total;
  std::stable_sort(known.begin(), known.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
  return known;
}

Species blend_species(const std::map<std::string, double>& mix) {
  const auto shares = mix_shares(mix);
  const Species& major = species_of(shares[0].first);
  if (shares.size() == 1 || major.palm) return major;
  using Pick = std::function<double(const Species&)>;
  const auto mean = [&](const Pick& pick) {
    double sum = 0;
    bool open = false;
    for (const auto& [id, share] : shares) {
      const double value = pick(species_of(id));
      sum += js::min(value, kOpenCeiling) * share;
      if (value == kOpen) open = true;
    }
    return open && sum >= kOpenCeiling * 0.95 ? kOpen : sum;
  };
  const auto round = [&](const Pick& pick) { return js::max(1, jsmath::round(mean(pick))); };
  bool same_habit = true;
  for (const auto& [id, share] : shares) same_habit = same_habit && (species_of(id).whorl > 0) == (major.whorl > 0);
  const auto shoot = [&](const Pick& pick) { return same_habit ? round(pick) : pick(major); };
  double lift = 0;
  for (std::size_t i = 0; i < shares.size(); i += 1) lift = i == 0 ? species_of(shares[0].first).lift : js::max(lift, species_of(shares[i].first).lift);
#define MEAN(field) mean([](const Species& s) { return s.field; })
#define WINDOW(field) std::array<double, 2>{MEAN(phenology.field[0]), MEAN(phenology.field[1])}
  Species out = major;
  out.cycles = round([](const Species& s) { return s.cycles; });
  out.height = MEAN(height);
  out.apical = MEAN(apical);
  out.vigor = MEAN(vigor);
  out.max_shoot = shoot([](const Species& s) { return s.max_shoot; });
  out.side_shoot = shoot([](const Species& s) { return s.side_shoot; });
  out.angle = MEAN(angle);
  out.straight = MEAN(straight);
  out.light = MEAN(light);
  out.up = MEAN(up);
  out.lateral_up = MEAN(lateral_up);
  out.weep = MEAN(weep);
  out.flat = MEAN(flat);
  out.crown_at = MEAN(crown_at);
  out.lift = lift;
  out.spread = MEAN(spread);
  out.cone = MEAN(cone);
  out.ceiling = MEAN(ceiling);
  out.shed = MEAN(shed);
  out.leaf_slots = round([](const Species& s) { return s.leaf_slots; });
  out.leaf_spread = MEAN(leaf_spread);
  out.hang = MEAN(hang);
  out.radius_tip = MEAN(radius_tip);
  out.pipe = MEAN(pipe);
  out.phenology.marcescent = MEAN(phenology.marcescent);
  out.phenology.drop_max = MEAN(phenology.drop_max);
  out.phenology.leaf = WINDOW(leaf);
  out.phenology.color = WINDOW(color);
  out.phenology.drop = WINDOW(drop);
  out.phenology.flush = WINDOW(flush);
#undef MEAN
#undef WINDOW
  return out;
}

}  // namespace keel
