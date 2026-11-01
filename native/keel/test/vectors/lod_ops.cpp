// The ops behind packages/lod: vectors/tools/lod-ops.ts, op for op. The selector and the queue are saved and reloaded through a run,
// so a matching answer shows both; a queue's closures are bound again by key.
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/lod.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::lod;

std::string sha(const std::vector<double>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double))));
}
Vec3 draw3(Draw& r, double scale) {
  const auto v = take<3>(r);
  return {(v[0] - 0.5) * scale, (v[1] - 0.5) * scale, (v[2] - 0.5) * scale};
}
LodView view_from(Draw& r) {
  LodView v;
  v.ortho = r() < 0.3;
  v.origin = draw3(r, 400);
  const double fy = r() * 2 - 1;
  v.forward = {0, fy, 0};
  v.k = 1 + r() * 8;
  v.tanHalfFov = 0.2 + r();
  v.height = 300 + std::floor(r() * 900);
  return v;
}
LodTerm term_from(Draw& r) {
  LodTerm t;
  t.error = r() * 4;
  const double kind = r();
  t.facing = kind < 0.25 ? Facing::Roof : kind < 0.5 ? Facing::Wall : Facing::Free;
  if (r() < 0.5) t.roofY = (r() - 0.5) * 200;
  return t;
}
LodNode node_from(Draw& r, int i) {
  LodNode n;
  n.key = "n" + std::to_string(i);
  n.lo = draw3(r, 600);
  const auto size = take<3>(r);
  n.hi = {n.lo[0] + size[0] * 20, n.lo[1] + size[1] * 20, n.lo[2] + size[2] * 20};
  const int levels = static_cast<int>(std::floor(r() * 4)) + 1;
  double count = 3000 + std::floor(r() * 9000);
  for (int l = 0; l < levels; l += 1) {
    n.levels.push_back(count);
    count = std::floor(count * 0.4);
    if (l + 1 < levels) {
      LodStep step;
      const int terms = static_cast<int>(std::floor(r() * 3)) + 1;
      for (int k = 0; k < terms; k += 1) step.terms.push_back(term_from(r));
      n.steps.push_back(std::move(step));
    }
  }
  return n;
}
void push_ranges(std::vector<double>& out, const std::vector<LodRange>& ranges) {
  out.push_back(static_cast<double>(ranges.size()));
  for (const LodRange& x : ranges) {
    out.push_back(x.offset);
    out.push_back(x.count);
    out.push_back(x.fade);
  }
}

}  // namespace

void add_lod_ops(Table& t) {
  t["lod.error"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in.at(1)); i += 1) {
      const LodView v = view_from(r);
      const LodNode n = node_from(r, 0);
      const Vec3 p = draw3(r, 600);
      const Vec3 q = nearest_point(p, n.lo, n.hi);
      out.insert(out.end(), q.begin(), q.end());
      out.push_back(box_distance(p, n.lo, n.hi));
      const NodeView w = view_of(v, n.lo, n.hi);
      out.push_back(w.distance);
      out.push_back(w.down);
      out.push_back(pixels_per_metre(v, w.distance));
      const LodTerm term = term_from(r);
      out.push_back(facing_visibility(term.facing, w.down, v.origin[1], term.roofY));
      out.push_back(term_error(v, term, w.distance, w.down));
      std::vector<double> errors;
      for (const LodStep& step : n.steps) {
        out.push_back(pixel_error(v, n.lo, n.hi, step));
        errors.push_back(pixel_error_at(v, step, w.distance, w.down));
      }
      const double limit = r() * 8;
      out.push_back(coarsest_under(errors, limit));
      const int level = static_cast<int>(std::floor(r() * 5)) - 1;
      const bool fades = r() < 0.5;
      const int to = static_cast<int>(std::floor(r() * 5)) - 1;
      const double fade_t = r() * 1.4 - 0.2;
      std::optional<LodFading> fading;
      if (fades) fading = LodFading{to, fade_t};
      push_ranges(out, ranges_of(level, fading, n.levels));
      out.push_back(pick_triangles(level, fading, n.levels));
    }
    return {sha(out)};
  };
  t["lod.select"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const unsigned long long count = u(in.at(1)), frames = u(in.at(2));
    LodPolicy policy;
    policy.tau = d(in.at(3));
    policy.fade = d(in.at(4));
    if (u(in.at(5)) > 0) policy.triangles = static_cast<double>(u(in.at(5)));
    std::vector<LodNode> nodes;
    for (unsigned long long i = 0; i < count; i += 1) nodes.push_back(node_from(r, static_cast<int>(i)));
    auto lod = std::make_unique<LodSelector>(policy);
    std::vector<double> out;
    for (unsigned long long f = 0; f < frames; f += 1) {
      LodView v = view_from(r);
      const double a = static_cast<double>(f) / static_cast<double>(frames);
      v.origin = {a * 500 - 250, 30, 40};
      const double dt = 0.016 + r() * 0.05;
      const std::size_t use = r() < 0.1 ? nodes.size() / 2 : nodes.size();
      const std::vector<LodPick> picks = lod->select(v, std::span<const LodNode>(nodes).first(use), dt);
      for (std::size_t i = 0; i < picks.size(); i += 1) {
        const LodPick& p = picks[i];
        out.push_back(p.level);
        out.push_back(p.fading ? p.fading->to : -2);
        out.push_back(p.fading ? p.fading->t : -2);
        out.push_back(p.distance);
        push_ranges(out, ranges_of(p.level, p.fading, nodes[i].levels));
      }
      out.push_back(lod->triangles());
      if (r() < 0.02) lod->reset();
      lod = std::make_unique<LodSelector>(LodSelector::load(lod->save(), policy));
    }
    return {sha(out)};
  };
  t["lod.grid"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<LodBox> items;
    for (unsigned long long i = 0; i < u(in.at(1)); i += 1) {
      LodBox b;
      b.lo = draw3(r, 300);
      const auto size = take<3>(r);
      b.hi = {b.lo[0] + size[0] * 9, b.lo[1] + size[1] * 9, b.lo[2] + size[2] * 9};
      items.push_back(b);
    }
    const std::vector<Tile> saved = grid_tiles(items, d(in.at(2)));
    std::vector<double> out;
    for (const Tile& x : load_tiles(save_tiles(saved))) {
      out.push_back(x.cell);
      out.insert(out.end(), x.members.begin(), x.members.end());
      out.insert(out.end(), x.lo.begin(), x.lo.end());
      out.insert(out.end(), x.hi.begin(), x.hi.end());
    }
    return {sha(out)};
  };
  t["lod.queue"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const double blocking = d(in.at(2));
    WorkQueueOptions options;
    options.blocking = blocking;
    options.labels = {"one", "two", "three"};
    auto log = std::make_shared<std::string>();
    auto q = std::make_shared<WorkQueue>(options);
    // A job whose key ends in `+` adds another when it runs, as a plan adds its meshes.
    std::function<std::function<void()>(const std::string&)> bind = [&, log, q_ref = &q](const std::string& key) -> std::function<void()> {
      return [&, log, key, q_ref]() {
        *log += key + ",";
        if (key.back() == '+') (*q_ref)->add({key + "x", 1, 2, std::nullopt, bind(key + "x")});
      };
    };
    const unsigned long long jobs = u(in.at(1));
    for (unsigned long long i = 0; i < jobs; i += 1) {
      const double stage = std::floor(r() * 4), cost = std::floor(r() * 9) - 1;
      const bool prioritised = r() < 0.5;
      const double priority = std::floor(r() * 5);
      const bool plan = r() < 0.2;
      const std::size_t again = r() < 0.1 && i > 0 ? static_cast<std::size_t>(i - 1) : static_cast<std::size_t>(i);
      const std::string key = "j" + std::to_string(again) + (plan ? "+" : "");
      q->add({key, stage, cost, prioritised ? std::optional<double>(priority) : std::nullopt, bind(key)});
    }
    std::vector<double> out;
    for (int guard = 0; guard < 1000 && q->pending() > 0; guard += 1) {
      out.push_back(q->stage());
      out.push_back(q->ready() ? 1 : 0);
      out.push_back(q->progress());
      out.push_back(static_cast<double>(q->pending()));
      *log += q->label() + ";";
      out.push_back(q->run(std::floor(r() * 12)));
      q = std::make_shared<WorkQueue>(WorkQueue::load(q->save(), options, bind));
    }
    out.push_back(q->stage());
    out.push_back(q->ready() ? 1 : 0);
    out.push_back(q->progress());
    return {sha(out), s(*log)};
  };
}

}  // namespace keel::vectors
