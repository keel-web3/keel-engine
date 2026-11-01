// The ops behind bake's draw plan: vectors/tools/bake-draw-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_detail.hpp"
#include "keel/bake_draw.hpp"
#include "keel/bake_indexed.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {

// bake_mesh_ops.cpp's scene maker.
BakeWorld draw_bake_world(Draw& r, int boxes, int wedges, int capsules, double far = 8);

namespace {

int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
template <class T>
std::string sha(const std::vector<T>& a) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T)))); }

using Matrix = std::shared_ptr<const std::array<double, 16>>;
Matrix hold(const std::array<float, 16>& m) {
  auto o = std::make_shared<std::array<double, 16>>();
  for (std::size_t i = 0; i < 16; i += 1) (*o)[i] = static_cast<double>(m[i]);
  return o;
}

std::vector<MeshDraw> draws_of(Draw& r, int n, double spread, bool runs) {
  std::vector<MeshDraw> draws;
  const auto matrix = [&] {
    MeshPlace p;
    p.x = r() * spread * 2 - spread;
    p.y = r() * 4;
    p.z = r() * spread * 2 - spread;
    p.yaw = r() * 6;
    p.scale = r() < 0.5 ? 1 : 0.5 + r();
    return hold(mesh_matrix(p));
  };
  for (int i = 0; static_cast<int>(draws.size()) < n; i += 1) {
    const std::string m = std::to_string(drawn(r, 6));
    const double k = runs ? 0.7 : r();
    if (k < 0.3) {
      const bool shader = r() < 0.3, sw = r() < 0.5;
      MeshDraw d;
      d.mesh = "m" + m;
      d.matrix = matrix();
      d.look = drawn(r, 40);
      MeshDrawLod lod{"c" + m, 0.05, std::nullopt};
      if (shader) lod.shader = MeshDrawLod::Shader{"s" + m, 0.3, 24};
      d.lod = lod;
      if (sw) d.owner = 1;
      draws.push_back(std::move(d));
    } else if (k < 0.4) {
      MeshDraw d;
      d.mesh = "m" + m;
      d.matrix = matrix();
      d.look = 3;
      auto parts = std::make_shared<std::vector<float>>(16 * 40);
      for (int p = 0; p < 40; p += 1) {
        MeshPlace q;
        q.yaw = p * 0.1;
        const auto one = mesh_matrix(q);
        std::copy(one.begin(), one.end(), parts->begin() + p * 16);
      }
      d.parts = parts;
      draws.push_back(std::move(d));
    } else if (k < 0.55) {
      const Matrix shared = matrix();
      const double seam = 7 + i;
      const std::shared_ptr<const std::vector<double>> bloom = r() < 0.5 ? std::make_shared<const std::vector<double>>(128, 0.5) : nullptr;
      const int count = 2 + drawn(r, 4);
      const bool bounded = r() < 0.5;
      for (int j = 0; j < count; j += 1) {
        MeshDraw d;
        d.mesh = "m" + m;
        d.matrix = shared;
        d.look = 5;
        d.seam = seam;
        d.region_land_batch = true;
        d.range = std::array<double, 2>{j * 300.0, 300};
        if (bounded) d.range_bounds = Bounds{-1, -1, -1, 1, 1, 1};
        d.bloom = bloom;
        draws.push_back(std::move(d));
      }
    } else if (k < 0.8) {
      const int count = (runs ? 9 : 3) + drawn(r, 14), owner = drawn(r, 3), chunk = 1 + drawn(r, 3);
      for (int j = 0; j < count; j += 1) {
        MeshDraw d;
        d.mesh = "m" + m;
        d.matrix = matrix();
        d.look = j;
        d.owner = owner;
        d.chunk = chunk;
        draws.push_back(std::move(d));
      }
    } else {
      const double fade = r(), flash = r(), light = r() * 2, chunk = r() * 40;
      const bool wiped = r() < 0.5;
      const double w0 = r(), w1 = r(), snow = r() * 2 - 0.5;
      const bool marked = r() < 0.5, inverted = r() < 0.5, with_glow = r() < 0.5, with_bloom = r() < 0.5, anchored = r() < 0.5;
      const double ax = r() * 10, ay = r() * 10, az = r() * 10, seam = r() < 0.2 ? 3 : 0;
      MeshDraw d;
      d.mesh = "m" + m;
      d.matrix = matrix();
      d.look = 9;
      d.fade = fade;
      d.flash = flash;
      d.light = light;
      d.chunk = chunk;
      d.snow = snow;
      d.marked = marked;
      d.fade_invert = inverted;
      if (seam != 0) d.seam = seam;
      if (wiped) d.wipe = std::array<double, 2>{w0, w1};
      if (with_glow) d.glow = std::make_shared<const std::vector<double>>(40, 0.25);
      if (with_bloom) {
        auto bloom = std::make_shared<std::vector<double>>(128, 0.001);
        (*bloom)[7] = 0.8;
        d.bloom = bloom;
      }
      if (anchored) d.anchor = std::array<double, 3>{ax, ay, az};
      draws.push_back(std::move(d));
    }
  }
  return draws;
}

}  // namespace

void add_bake_draw_ops(Table& t) {
  t["bake.host.draw.bloom"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    std::vector<std::uint8_t> bytes;
    std::string names;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const int n = 1 + drawn(r, 4);
      std::vector<std::shared_ptr<const std::vector<double>>> rows;
      for (int q = 0; q < n; q += 1) {
        const bool none = r() < 0.2, lit = r() < 0.7;
        const int size = drawn(r, 170);
        auto row = std::make_shared<std::vector<double>>(static_cast<std::size_t>(size));
        for (int k = 0; k < size; k += 1) (*row)[static_cast<std::size_t>(k)] = (k & 3) == 3 && !lit ? r() * 0.001 : r() * 1.4 - 0.2;
        rows.push_back(none ? nullptr : row);
      }
      const int w = 32 + drawn(r, 400), h = 32 + drawn(r, 300);
      const double reach = r() * 8 - 0.5;
      const bool has_rect = r() < 0.7;
      const int x = drawn(r, w), y = drawn(r, h), rw = drawn(r, w), rh = drawn(r, h);
      const bool has_clip = r() < 0.3;
      const int cx = drawn(r, w), cy = drawn(r, h), cw = drawn(r, w), ch = drawn(r, h);
      const bool cache_off = r() < 0.2, sep = r() < 0.5;
      BloomPlanInput p;
      p.rows = rows;
      p.width = w;
      p.height = h;
      p.reach = reach;
      if (has_rect) p.rect = std::array<double, 4>{static_cast<double>(x), static_cast<double>(y), static_cast<double>(rw), static_cast<double>(rh)};
      if (has_clip) p.clip = std::array<double, 4>{static_cast<double>(cx), static_cast<double>(cy), static_cast<double>(cw), static_cast<double>(ch)};
      p.cache = !cache_off;
      p.separable = sep;
      const BloomPlan b = plan_bloom(p);
      std::vector<double> calls;
      std::string programs;
      const auto rect = [&](const std::array<double, 4>& q) { calls.insert(calls.end(), q.begin(), q.end()); };
      if (b.draws) {
        if (b.cached) {
          rect(b.emission);
          programs = "Bloom emission,";
          if (b.separable) {
            rect(b.horizontal);
            calls.push_back(b.radius);
            programs += "Bloom horizontal,Bloom vertical";
          } else {
            rect(b.reduction);
            rect(b.mask);
            calls.push_back(b.radius);
            programs += "Bloom occupancy reduction,Bloom tile mask,Bloom cached";
          }
        } else programs = "Bloom direct";
        calls.push_back(b.radius);
        if (b.scissored) rect(b.area);
        if (p.clip) rect(*p.clip);
      }
      out.push_back(static_cast<double>(calls.size()));
      out.insert(out.end(), calls.begin(), calls.end());
      bytes.insert(bytes.end(), b.table.begin(), b.table.end());
      names += (i ? "|" : "") + programs;
    }
    return {sha(out), sha(bytes), s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(names.data()), names.size())))};
  };
  t["bake.host.draw.caches"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> log;
    double made = 0;
    const auto create = [&](double w, double h) {
      made += 1;
      for (const double v : {1.0, w, h, made}) log.push_back(v);
      return made;
    };
    const auto dispose = [&](double& v) {
      log.push_back(2);
      log.push_back(v);
    };
    SizeCache<double> a(2, create, dispose);
    TargetCache<double> b(2, create, dispose);
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double w = 10 + drawn(r, 3), h = 10 + drawn(r, 3), pw = 10 + drawn(r, 2), ph = 10 + drawn(r, 2);
      const double x = a.get(w, h), y = b.get(w, h, pw, ph);
      log.push_back(x);
      log.push_back(y);
      const auto st = b.stats();
      log.push_back(st.workspaces);
      log.push_back(st.pixels);
    }
    return {sha(log)};
  };
  t["bake.host.draw.plan"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const unsigned long long bits = u(in[1]);
    const double W = 640, H = 360;
    MeshTable table;
    if (bits & 1) table.prepare_instances();
    LookMeshOptions o;
    o.around = 16;
    o.rings = 4;
    LookMeshOptions flat = o;
    flat.chord_error = 0.05;
    flat.shader_lod = false;
    for (int i = 0; i < 6; i += 1) {
      const int b = 1 + drawn(r, 3), w = drawn(r, 2), c = 4 + drawn(r, 10);
      const BakeWorld world = draw_bake_world(r, b, w, c);
      const LookMesh fine = look_mesh(world, o), coarse = look_mesh(world, flat), shader = capsule_shader_mesh(world, 0.3, o);
      table.set("m" + std::to_string(i), &fine);
      table.set("c" + std::to_string(i), &coarse);
      table.set("s" + std::to_string(i), &shader);
    }
    if (bits & 2) table.prepare_instances();
    const bool persp = bits & 4;
    const int ppm = 1 + drawn(r, 3) * 4;
    const double spread = 6 + r() * 60, cx = r() * 10, cz = r() * 10, yaw = r() * 6, ex = r() * 60 - 30, ey = 10 + r() * 30, ez = r() * 60 - 30, fov = 0.5 + r();
    const std::vector<MeshDraw> draws = draws_of(r, static_cast<int>(u(in[2])), spread, bits & 32768);
    const unsigned long long mode = (bits >> 3) & 3, shadows = (bits >> 5) & 3;
    MeshPlanStyle st;
    st.lod = !(bits & 128);
    st.cull = !(bits & 256);
    st.mesh_instances = bits & 512;
    st.shadow_lod = bits & 1024;
    st.region_land_batch = !(bits & 2048);
    st.bloom_scissor = !(bits & 4096);
    st.shader_lod = mode == 1 ? ShaderLodMode::on : mode == 2 ? ShaderLodMode::off : ShaderLodMode::automatic;
    if (shadows == 1) st.shadows = false;
    if (shadows == 2) {
      st.shadow_strength = 0.5;
      st.shadow_size = 2048;
      st.shadow_cull = false;
    }
    st.weather = bits & 8192;
    if (bits & 16384) st.bloom = 0;
    MeshPlan plan;
    if (persp) {
      Shot shot;
      shot.persp = true;
      shot.eye = {ex, ey, ez};
      shot.target = {0, 0, 0};
      shot.fov = fov;
      plan = plan_mesh_draw(table, projection_of(shot, W, H), draws, st, W, H);
    } else {
      PixelViewSpec v;
      v.center = {cx, 0, cz};
      v.yaw = yaw;
      v.pitch = 0.7;
      v.pixels_per_metre = ppm;
      v.width = W;
      v.height = H;
      plan = plan_mesh_draw(table, pixel_view(v), draws, st, W, H);
    }
    std::vector<double> out;
    std::map<int, double> order;
    const auto ordinal = [&](int g) {
      const auto at = order.find(g);
      if (at != order.end()) return at->second;
      const double o2 = static_cast<double>(order.size());
      order[g] = o2;
      return o2;
    };
    const auto many = [&](std::span<const double> v) { out.insert(out.end(), v.begin(), v.end()); };
    for (const MeshShadowDraw& q : plan.shadows) {
      const double ord = ordinal(q.geometry);
      for (const double v : {0.0, ord, q.count, q.offset}) out.push_back(v);
      many(*q.matrix);
      out.push_back(q.parts ? 1 : 0);
    }
    for (const MeshSubmission& q : plan.submissions) {
      const double ord = ordinal(q.geometry);
      for (const double v : {1.0, ord, q.count, q.offset, static_cast<double>(q.instances), q.analytic ? 1.0 : 0.0}) out.push_back(v);
      if (q.instances == 1) {
        many(*q.model);
        many(q.snap);
        many(q.anchor);
        out.push_back(q.look);
        out.push_back(q.draw);
      } else {
        for (std::size_t k = 0; k < static_cast<std::size_t>(q.instances) * 24; k += 1) out.push_back(static_cast<double>(plan.batch[q.batch_at + k]));
      }
      for (const double v : {q.owner, q.chunk, q.marked, q.snow}) out.push_back(v);
      many(q.wipe);
      many(q.fx);
      std::array<float, kSlots> glow{};
      if (q.glow) for (std::size_t j = 0; j < std::min<std::size_t>(kSlots, q.glow->size()); j += 1) glow[j] = static_cast<float>((*q.glow)[j]);
      for (const float g : glow) out.push_back(static_cast<double>(g));
      out.push_back(q.parts ? 1 : 0);
      if (q.analytic) {
        const Bounds& b = *q.analytic_bounds;
        for (const double v : {b[0], b[1], b[2], std::max(1e-4, b[3] - b[0]), std::max(1e-4, b[4] - b[1]), std::max(1e-4, b[5] - b[2])}) out.push_back(v);
      }
    }
    const MeshPlanStats& x = plan.stats;
    double bytes = 0;
    for (int i = 0; i < 6; i += 1) for (const char* k : {"m", "c", "s"}) {
      const MeshTable::Geometry* g = table.find(k + std::to_string(i));
      bytes += g->bytes;
      if (g->candidate >= 0) bytes += table.geometry(g->candidate).bytes;
    }
    for (const double v : {x.drawn, x.culled, x.reduced, x.shader_reduced, x.submissions, x.instanced, x.triangles, x.shadow_reduced, x.shadow_drawn, x.shadow_triangles, x.bloom_pixels, table.held(), bytes}) out.push_back(v);
    if (x.submissions != 0) {
      out.push_back(plan.chunk_max);
      many(plan.sun);
      out.push_back(plan.shadow_k);
    }
    return {sha(out), u(static_cast<unsigned long long>(x.submissions)), u(static_cast<unsigned long long>(x.shader_reduced)), u(static_cast<unsigned long long>(x.instanced)), u(static_cast<unsigned long long>(x.reduced))};
  };
  t["bake.host.draw.rules"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    const auto glow = std::make_shared<const std::vector<double>>(1, 0);
    const auto m = std::make_shared<const std::array<double, 16>>();
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      std::vector<double> row;
      const int n = 4 + drawn(r, 140);
      for (int j = 0; j < n; j += 1) {
        const bool zero = r() < 0.9;
        row.push_back(zero ? 0 : r() * 0.006);
      }
      out.push_back(has_bloom(row) ? 1 : 0);
      const auto pick = [&] {
        MeshDraw o;
        o.mesh = "a";
        o.matrix = m;
        const int k = drawn(r, 13), v = drawn(r, 2);
        if (k == 0 && v) o.parts = std::make_shared<const std::vector<float>>(16);
        if (k == 1 && v) o.range = std::array<double, 2>{0, 1};
        if (k == 2 && v) o.region_land_batch = true;
        if (k == 3 && v) o.glow = glow;
        if (k == 4) o.owner = v;
        if (k == 5) o.light = v;
        if (k == 6) o.flash = v;
        if (k == 7) o.fade = v;
        if (k == 8) o.fade_invert = v != 0;
        if (k == 9) o.chunk = v;
        if (k == 10) o.marked = v != 0;
        if (k == 11) o.snow = v;
        if (k == 12 && v) o.wipe = std::array<double, 2>{1, 1};
        return o;
      };
      const MeshDraw a = pick(), b = pick();
      out.push_back(compatible_mesh_instances(a, b) ? 1 : 0);
    }
    out.push_back(0);
    return {sha(out)};
  };
}

}  // namespace keel::vectors
